// AC6 Vulkan, paso 18: ver ac6_vk_present.h. Código propio.

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "ac6_vk_present.h"

#include <plume_vulkan.h>

#include <rex/logging.h>

#include <bit>
#include <atomic>
#include <condition_variable>
#include <cstring>
#include <mutex>

namespace ac6::vk::present {
namespace {

constexpr uint32_t kImages = 6;  // el CP y la composición van como mucho 3 cuadros por detrás

struct SharedImage {
  std::unique_ptr<plume::RenderTexture> texture;
  uint32_t width = 0, height = 0;
  int kind = 0;  // 0: R8G8B8A8; 1: R10G10B10A2; 2: R32_FLOAT; 3: R32G32_FLOAT
  uint64_t token = 0, generation = 0;  // E1: último cuadro publicado con ella; se recrea
};
uint64_t g_generation = 0;

std::mutex g_mutex;
std::condition_variable g_cv;
VkSemaphore g_semaphore = VK_NULL_HANDLE;
SharedImage g_images[kImages], g_depth[kImages], g_prehud[kImages], g_hud[kImages], g_ids[kImages];
uint32_t g_next = 0, g_current = 0;
bool g_failed = false;
uint64_t g_value = 0;

// Cuadros publicados por el hilo de grabación.
struct Published {
  int32_t image = -1;
  uint64_t value = 0;
  FsrShared fsr;
  bool gamma = false;
};
Published g_published[kImages];
FsrShared g_current_fsr;
bool g_current_gamma = false;

// Rampa de gamma (E1.1): la escribe el hilo del CP y la lee el de grabación.
std::mutex g_gamma_mutex;
uint32_t g_gamma_table[256] = {}, g_gamma_pwl[384] = {};
uint64_t g_gamma_generation = 0;
uint64_t g_publish_count = 0, g_acquire_count = 0;
// Activo desde SetNative (lo llama el CP antes del primer cuadro).
std::atomic<bool> g_native{false};
VkDevice g_vk = VK_NULL_HANDLE;

bool CreateNativeSemaphore(plume::VulkanDevice* dev) {
  VkSemaphoreTypeCreateInfo type{VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO};
  type.semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE;
  VkSemaphoreCreateInfo info{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, &type};
  g_vk = dev->vk;
  return vkCreateSemaphore(dev->vk, &info, nullptr, &g_semaphore) == VK_SUCCESS;
}

void Release(SharedImage& s) { s = SharedImage{}; }

bool CreateImage(plume::VulkanDevice* dev, SharedImage& s, uint32_t width, uint32_t height, int kind) {
  if (s.texture) vkDeviceWaitIdle(dev->vk);  // cambio de tamaño
  Release(s);
  const plume::RenderFormat plume_format = kind == 3 ? plume::RenderFormat::R32G32_FLOAT
                                           : kind == 2 ? plume::RenderFormat::R32_FLOAT
                                           : kind      ? plume::RenderFormat::R10G10B10A2_UNORM
                                                       : plume::RenderFormat::R8G8B8A8_UNORM;
  // Textura de plume (la composición la muestrea y las capturas la copian).
  s.texture = dev->createTexture(
      plume::RenderTextureDesc::Texture2D(width, height, 1, plume_format, plume::RenderTextureFlag::RENDER_TARGET));
  if (!s.texture) return false;
  s.width = width;
  s.height = height;
  s.kind = kind;
  s.generation = ++g_generation;
  s.token = 0;
  return true;
}

// Copia `source` (en SHADER_READ) a la imagen del anillo, que queda en GENERAL.
bool CopyTo(plume::VulkanDevice* dev, plume::RenderCommandList* list, plume::RenderTexture* source, SharedImage& s,
            uint32_t width, uint32_t height, int kind) {
  if ((!s.texture || s.width != width || s.height != height || s.kind != kind) &&
      !CreateImage(dev, s, width, height, kind)) {
    g_failed = kind < 2;
    REXLOG_ERROR("AC6 VK presentar: no se pudo crear la imagen {}x{} (clase {})", width, height, kind);
    return false;
  }
  static_cast<plume::VulkanTexture*>(s.texture.get())->textureLayout = plume::RenderTextureLayout::UNKNOWN;
  list->barriers(plume::RenderBarrierStage::COPY,
                 plume::RenderTextureBarrier(source, plume::RenderTextureLayout::COPY_SOURCE));
  list->barriers(plume::RenderBarrierStage::COPY,
                 plume::RenderTextureBarrier(s.texture.get(), plume::RenderTextureLayout::COPY_DEST));
  list->copyTextureRegion(plume::RenderTextureCopyLocation::Subresource(s.texture.get()),
                          plume::RenderTextureCopyLocation::Subresource(source));
  list->barriers(plume::RenderBarrierStage::GRAPHICS,
                 plume::RenderTextureBarrier(source, plume::RenderTextureLayout::SHADER_READ));
  list->barriers(plume::RenderBarrierStage::GRAPHICS,
                 plume::RenderTextureBarrier(s.texture.get(), plume::RenderTextureLayout::GENERAL));
  return true;
}

}  // namespace

bool Copy(plume::RenderDevice* device, plume::RenderCommandList* list, plume::RenderTexture* source,
          uint32_t width, uint32_t height, bool ten_bits, FsrFrame* fsr, bool gamma, uint64_t movie_tag) {
  std::lock_guard lock(g_mutex);
  const bool native = g_native.load(std::memory_order_relaxed);
  if (!native || g_failed) return false;
  auto* dev = static_cast<plume::VulkanDevice*>(device);
  if (!g_semaphore && !CreateNativeSemaphore(dev)) {
    g_failed = true;
    REXLOG_ERROR("AC6 VK presentar: no se pudo crear la barrera");
    return false;
  }
  if (!CopyTo(dev, list, source, g_images[g_next], width, height, ten_bits ? 1 : 0)) return false;
  g_current_fsr = FsrShared{};
  g_current_fsr.disc_movie = movie_tag != 0;
  g_current_fsr.movie_tag = movie_tag;
  if (fsr && fsr->wanted) {
    g_current_fsr.valid = true;
    g_current_fsr.jitter_x = fsr->jitter_x;
    g_current_fsr.jitter_y = fsr->jitter_y;
    g_current_fsr.draws = std::move(fsr->draws);
    g_current_fsr.cameras = std::move(fsr->cameras);
    if (fsr->depth && CopyTo(dev, list, fsr->depth, g_depth[g_next], fsr->width, fsr->height, 2))
      g_current_fsr.depth = true;
    if (fsr->prehud && CopyTo(dev, list, fsr->prehud, g_prehud[g_next], fsr->width, fsr->height,
                              fsr->hud && fsr->ten_bits ? 1 : 0))
      g_current_fsr.prehud = true;
    if (fsr->hud && g_current_fsr.prehud &&
        CopyTo(dev, list, fsr->hud, g_hud[g_next], fsr->hud_width, fsr->hud_height, 0))
      g_current_fsr.hud = true;
    if (fsr->ids && g_current_fsr.depth &&
        CopyTo(dev, list, fsr->ids, g_ids[g_next], fsr->width, fsr->height, 3)) {
      g_current_fsr.ids = true;
      g_current_fsr.objects = std::move(fsr->objects);
    }
  }
  g_current_gamma = gamma;
  g_current = g_next;
  g_next = (g_next + 1) % kImages;
  return true;
}

void Submitted(plume::RenderCommandQueue* queue, bool copied) {
  uint64_t value = 0;
  if (copied) {
    auto* q = static_cast<plume::VulkanCommandQueue*>(queue);
    value = ++g_value;
    VkTimelineSemaphoreSubmitInfo timeline{VK_STRUCTURE_TYPE_TIMELINE_SEMAPHORE_SUBMIT_INFO};
    timeline.signalSemaphoreValueCount = 1;
    timeline.pSignalSemaphoreValues = &value;
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.pNext = &timeline;
    submit.signalSemaphoreCount = 1;
    submit.pSignalSemaphores = &g_semaphore;
    std::lock_guard lock(*q->queue->mutex);
    vkQueueSubmit(q->queue->vk, 1, &submit, VK_NULL_HANDLE);
  }
  {
    std::lock_guard lock(g_mutex);
    Published& p = g_published[g_publish_count % kImages];
    p.image = copied ? int32_t(g_current) : -1;
    p.value = value;
    p.fsr = copied ? std::move(g_current_fsr) : FsrShared{};
    p.gamma = copied && g_current_gamma;
    ++g_publish_count;
    if (copied) g_images[g_current].token = g_publish_count;
  }
  g_cv.notify_all();
}

bool AcquireNative(bool& ten_bits, FsrShared& fsr, bool* gamma_applied, uint64_t* token) {
  if (gamma_applied) *gamma_applied = false;
  if (token) *token = 0;
  std::unique_lock lock(g_mutex);
  if (g_failed || !g_native.load(std::memory_order_relaxed)) return false;
  ++g_acquire_count;
  // Cada intercambio del CP es un Swap del juego, en el mismo orden.
  if (!g_cv.wait_for(lock, std::chrono::milliseconds(250), [] { return g_publish_count >= g_acquire_count; }))
    g_acquire_count = g_publish_count;
  if (g_publish_count > g_acquire_count + 3) g_acquire_count = g_publish_count;
  if (!g_acquire_count || !g_publish_count) return false;
  const Published& p = g_published[(g_acquire_count - 1) % kImages];
  if (p.image < 0) return false;
  ten_bits = g_images[p.image].kind == 1;
  fsr = p.fsr;
  if (gamma_applied) *gamma_applied = p.gamma;
  if (token) *token = g_acquire_count;
  return true;
}

void SetNative() {
  std::lock_guard lock(g_mutex);
  if (g_native.exchange(true)) return;
  g_acquire_count = g_publish_count;
  REXLOG_ERROR("AC6 VK presentar: imágenes y barrera de Vulkan");
}

bool Native() { return g_native.load(std::memory_order_relaxed); }

uint64_t CompletedValue() {
  uint64_t v = 0;
  if (g_semaphore && g_vk) vkGetSemaphoreCounterValue(g_vk, g_semaphore, &v);
  return v;
}

std::unique_lock<std::mutex> LockImages() { return std::unique_lock<std::mutex>(g_mutex); }

bool FindSource(uint64_t token, Source& out) {
  if (!token || g_failed) return false;
  for (const SharedImage& s : g_images) {
    if (s.token != token || !s.texture) continue;
    const Published& p = g_published[(token - 1) % kImages];
    out.texture = s.texture.get();
    out.width = s.width;
    out.height = s.height;
    out.ten_bits = s.kind == 1;
    out.generation = s.generation;
    out.semaphore = uint64_t(g_semaphore);
    out.value = p.value;
    const int32_t i = int32_t(&s - g_images);
    if (p.image != i) return false;  // la ranura ya es de otro cuadro
    if (p.fsr.depth && g_depth[i].texture) out.depth = g_depth[i].texture.get();
    if (p.fsr.prehud && g_prehud[i].texture) {
      out.prehud = g_prehud[i].texture.get();
      out.fsr_width = g_prehud[i].width;
      out.fsr_height = g_prehud[i].height;
      out.prehud_ten_bits = g_prehud[i].kind == 1;
    }
    if (p.fsr.hud && g_hud[i].texture) {
      out.hud = g_hud[i].texture.get();
      out.hud_width = g_hud[i].width;
      out.hud_height = g_hud[i].height;
    }
    if (p.fsr.ids && g_ids[i].texture) out.ids = g_ids[i].texture.get();
    return true;
  }
  return false;
}

void SetGammaRamp(const uint32_t* table256, const uint32_t* pwl384) {
  std::lock_guard lock(g_gamma_mutex);
  if (g_gamma_generation && !std::memcmp(g_gamma_table, table256, sizeof(g_gamma_table)) &&
      !std::memcmp(g_gamma_pwl, pwl384, sizeof(g_gamma_pwl)))
    return;
  std::memcpy(g_gamma_table, table256, sizeof(g_gamma_table));
  std::memcpy(g_gamma_pwl, pwl384, sizeof(g_gamma_pwl));
  ++g_gamma_generation;
}

uint64_t GammaRamp(uint32_t* table256, uint32_t* pwl384) {
  std::lock_guard lock(g_gamma_mutex);
  std::memcpy(table256, g_gamma_table, sizeof(g_gamma_table));
  std::memcpy(pwl384, g_gamma_pwl, sizeof(g_gamma_pwl));
  return g_gamma_generation;
}

void Shutdown(plume::RenderDevice* device) {
  std::lock_guard lock(g_mutex);
  auto* dev = static_cast<plume::VulkanDevice*>(device);
  vkDeviceWaitIdle(dev->vk);  // las señales de la barrera
  for (auto* images : {g_images, g_depth, g_prehud, g_hud, g_ids})
    for (uint32_t i = 0; i < kImages; ++i) Release(images[i]);
  if (g_semaphore) vkDestroySemaphore(dev->vk, g_semaphore, nullptr);
  g_semaphore = VK_NULL_HANDLE;
  g_failed = true;
}

}  // namespace ac6::vk::present

namespace ac6::vk {
bool VulkanUsable() {
  // Con el cargador del sistema y sin plume (aún no hay dispositivo): instancia 1.2 y una tarjeta que la admita.
  HMODULE dll = LoadLibraryExW(L"vulkan-1.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
  if (!dll) return false;
  auto get = PFN_vkGetInstanceProcAddr(GetProcAddress(dll, "vkGetInstanceProcAddr"));
  auto create = get ? PFN_vkCreateInstance(get(nullptr, "vkCreateInstance")) : nullptr;
  bool usable = false;
  VkInstance instance = VK_NULL_HANDLE;
  VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
  app.pApplicationName = "Garuda";
  app.apiVersion = VK_API_VERSION_1_2;
  VkInstanceCreateInfo info{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
  info.pApplicationInfo = &app;
  if (create && create(&info, nullptr, &instance) == VK_SUCCESS) {
    auto enumerate = PFN_vkEnumeratePhysicalDevices(get(instance, "vkEnumeratePhysicalDevices"));
    auto properties = PFN_vkGetPhysicalDeviceProperties(get(instance, "vkGetPhysicalDeviceProperties"));
    auto destroy = PFN_vkDestroyInstance(get(instance, "vkDestroyInstance"));
    uint32_t n = 0;
    if (enumerate && properties && enumerate(instance, &n, nullptr) == VK_SUCCESS && n) {
      std::vector<VkPhysicalDevice> devices(n);
      enumerate(instance, &n, devices.data());
      for (VkPhysicalDevice d : devices) {
        VkPhysicalDeviceProperties p{};
        properties(d, &p);
        if (p.apiVersion >= VK_API_VERSION_1_2 && p.deviceType != VK_PHYSICAL_DEVICE_TYPE_CPU) usable = true;
      }
    }
    if (destroy) destroy(instance, nullptr);
  }
  FreeLibrary(dll);
  return usable;
}
}  // namespace ac6::vk
