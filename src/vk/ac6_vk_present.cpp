// AC6 Vulkan, paso 18: ver ac6_vk_present.h. Código propio.

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <d3d12.h>
#include <wrl/client.h>

#include "ac6_vk_present.h"

#include <plume_vulkan.h>

#include <rex/logging.h>

#include <bit>
#include <condition_variable>
#include <mutex>

namespace ac6::vk::present {
namespace {

using Microsoft::WRL::ComPtr;

constexpr uint32_t kImages = 6;  // el CP y la GPU de D3D12 van como mucho 3 cuadros por detrás

struct SharedImage {
  ComPtr<ID3D12Resource> resource;
  VkDeviceMemory memory = VK_NULL_HANDLE;
  std::unique_ptr<plume::VulkanTexture> texture;
  uint32_t width = 0, height = 0;
  bool ten_bits = false;
};

std::mutex g_mutex;
std::condition_variable g_cv;
ComPtr<ID3D12Device> g_d3d;
ComPtr<ID3D12Fence> g_fence;
VkSemaphore g_semaphore = VK_NULL_HANDLE;
SharedImage g_images[kImages];
uint32_t g_next = 0, g_current = 0;
bool g_failed = false;
uint64_t g_value = 0;

// Cuadros publicados por el hilo de grabación.
struct Published {
  int32_t image = -1;
  uint64_t value = 0;
};
Published g_published[kImages];
uint64_t g_publish_count = 0, g_acquire_count = 0;

bool CreateFenceAndSemaphore(plume::VulkanDevice* dev) {
  if (FAILED(g_d3d->CreateFence(0, D3D12_FENCE_FLAG_SHARED, IID_PPV_ARGS(&g_fence)))) return false;
  HANDLE handle = nullptr;
  if (FAILED(g_d3d->CreateSharedHandle(g_fence.Get(), nullptr, GENERIC_ALL, nullptr, &handle))) return false;
  VkSemaphoreCreateInfo info{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
  bool ok = vkCreateSemaphore(dev->vk, &info, nullptr, &g_semaphore) == VK_SUCCESS;
  auto import = PFN_vkImportSemaphoreWin32HandleKHR(vkGetDeviceProcAddr(dev->vk, "vkImportSemaphoreWin32HandleKHR"));
  if (ok && import) {
    VkImportSemaphoreWin32HandleInfoKHR i{VK_STRUCTURE_TYPE_IMPORT_SEMAPHORE_WIN32_HANDLE_INFO_KHR};
    i.semaphore = g_semaphore;
    i.handleType = VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_D3D12_FENCE_BIT;
    i.handle = handle;
    ok = import(dev->vk, &i) == VK_SUCCESS;
  } else {
    ok = false;
  }
  CloseHandle(handle);
  return ok;
}

void Release(plume::VulkanDevice* dev, SharedImage& s) {
  if (s.texture) {
    const VkImage image = s.texture->vk;
    s.texture.reset();  // no es dueña de la imagen
    vkDestroyImage(dev->vk, image, nullptr);
  }
  if (s.memory) vkFreeMemory(dev->vk, s.memory, nullptr);
  s = SharedImage{};
}

bool CreateImage(plume::VulkanDevice* dev, SharedImage& s, uint32_t width, uint32_t height, bool ten_bits) {
  if (s.texture) {
    vkDeviceWaitIdle(dev->vk);  // cambio de tamaño
    s.resource.Detach();        // D3D12 aún puede estar leyéndola (muy rara vez: se deja)
  }
  Release(dev, s);
  D3D12_HEAP_PROPERTIES heap{};
  heap.Type = D3D12_HEAP_TYPE_DEFAULT;
  D3D12_RESOURCE_DESC desc{};
  desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
  desc.Width = width;
  desc.Height = height;
  desc.DepthOrArraySize = 1;
  desc.MipLevels = 1;
  desc.Format = ten_bits ? DXGI_FORMAT_R10G10B10A2_UNORM : DXGI_FORMAT_R8G8B8A8_UNORM;
  desc.SampleDesc.Count = 1;
  desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET | D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS;
  if (FAILED(g_d3d->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_SHARED, &desc, D3D12_RESOURCE_STATE_COMMON,
                                            nullptr, IID_PPV_ARGS(&s.resource))))
    return false;
  HANDLE handle = nullptr;
  if (FAILED(g_d3d->CreateSharedHandle(s.resource.Get(), nullptr, GENERIC_ALL, nullptr, &handle))) return false;

  const VkFormat format = ten_bits ? VK_FORMAT_A2B10G10R10_UNORM_PACK32 : VK_FORMAT_R8G8B8A8_UNORM;
  VkExternalMemoryImageCreateInfo external{VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO};
  external.handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_D3D12_RESOURCE_BIT;
  VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
  info.pNext = &external;
  info.imageType = VK_IMAGE_TYPE_2D;
  info.format = format;
  info.extent = {width, height, 1};
  info.mipLevels = 1;
  info.arrayLayers = 1;
  info.samples = VK_SAMPLE_COUNT_1_BIT;
  info.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
  VkImage image = VK_NULL_HANDLE;
  bool ok = vkCreateImage(dev->vk, &info, nullptr, &image) == VK_SUCCESS;
  auto properties =
      PFN_vkGetMemoryWin32HandlePropertiesKHR(vkGetDeviceProcAddr(dev->vk, "vkGetMemoryWin32HandlePropertiesKHR"));
  VkMemoryWin32HandlePropertiesKHR props{VK_STRUCTURE_TYPE_MEMORY_WIN32_HANDLE_PROPERTIES_KHR};
  ok = ok && properties &&
       properties(dev->vk, VK_EXTERNAL_MEMORY_HANDLE_TYPE_D3D12_RESOURCE_BIT, handle, &props) == VK_SUCCESS;
  if (ok) {
    VkMemoryRequirements req;
    vkGetImageMemoryRequirements(dev->vk, image, &req);
    const uint32_t both = props.memoryTypeBits & req.memoryTypeBits;
    const uint32_t bits = both ? both : props.memoryTypeBits;
    VkImportMemoryWin32HandleInfoKHR import{VK_STRUCTURE_TYPE_IMPORT_MEMORY_WIN32_HANDLE_INFO_KHR};
    import.handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_D3D12_RESOURCE_BIT;
    import.handle = handle;
    VkMemoryDedicatedAllocateInfo dedicated{VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO};
    dedicated.pNext = &import;
    dedicated.image = image;
    VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    alloc.pNext = &dedicated;
    alloc.allocationSize = req.size;
    alloc.memoryTypeIndex = uint32_t(std::countr_zero(bits));
    ok = bits && vkAllocateMemory(dev->vk, &alloc, nullptr, &s.memory) == VK_SUCCESS &&
         vkBindImageMemory(dev->vk, image, s.memory, 0) == VK_SUCCESS;
  }
  CloseHandle(handle);
  if (!ok) {
    if (image) vkDestroyImage(dev->vk, image, nullptr);
    return false;
  }
  s.texture = std::make_unique<plume::VulkanTexture>(dev, image);
  s.texture->desc = plume::RenderTextureDesc::Texture2D(
      width, height, 1, ten_bits ? plume::RenderFormat::R10G10B10A2_UNORM : plume::RenderFormat::R8G8B8A8_UNORM);
  s.texture->imageFormat = format;
  s.texture->fillSubresourceRange();
  s.width = width;
  s.height = height;
  s.ten_bits = ten_bits;
  return true;
}

}  // namespace

bool Copy(plume::RenderDevice* device, plume::RenderCommandList* list, plume::RenderTexture* source,
          uint32_t width, uint32_t height, bool ten_bits) {
  std::lock_guard lock(g_mutex);
  if (!g_d3d || g_failed) return false;
  auto* dev = static_cast<plume::VulkanDevice*>(device);
  if (!g_semaphore && !CreateFenceAndSemaphore(dev)) {
    g_failed = true;
    REXLOG_ERROR("AC6 VK presentar: no se pudo compartir la barrera con D3D12");
    return false;
  }
  SharedImage& s = g_images[g_next];
  if ((!s.texture || s.width != width || s.height != height || s.ten_bits != ten_bits) &&
      !CreateImage(dev, s, width, height, ten_bits)) {
    g_failed = true;
    REXLOG_ERROR("AC6 VK presentar: no se pudo compartir la imagen {}x{} con D3D12", width, height);
    return false;
  }
  s.texture->textureLayout = plume::RenderTextureLayout::UNKNOWN;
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
  g_current = g_next;
  g_next = (g_next + 1) % kImages;
  return true;
}

void Submitted(plume::RenderCommandQueue* queue, bool copied) {
  uint64_t value = 0;
  if (copied) {
    auto* q = static_cast<plume::VulkanCommandQueue*>(queue);
    value = ++g_value;
    VkD3D12FenceSubmitInfoKHR values{VK_STRUCTURE_TYPE_D3D12_FENCE_SUBMIT_INFO_KHR};
    values.signalSemaphoreValuesCount = 1;
    values.pSignalSemaphoreValues = &value;
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.pNext = &values;
    submit.signalSemaphoreCount = 1;
    submit.pSignalSemaphores = &g_semaphore;
    std::lock_guard lock(*q->queue->mutex);
    vkQueueSubmit(q->queue->vk, 1, &submit, VK_NULL_HANDLE);
  }
  {
    std::lock_guard lock(g_mutex);
    g_published[g_publish_count % kImages] = {copied ? int32_t(g_current) : -1, value};
    ++g_publish_count;
  }
  g_cv.notify_all();
}

ID3D12Resource* Acquire(ID3D12Device* device, ID3D12CommandQueue* queue, bool& ten_bits) {
  std::unique_lock lock(g_mutex);
  if (g_failed) return nullptr;
  if (!g_d3d) {
    g_d3d = device;
    g_acquire_count = g_publish_count;
    return nullptr;
  }
  ++g_acquire_count;
  // Cada intercambio del CP es un Swap del juego, en el mismo orden.
  if (!g_cv.wait_for(lock, std::chrono::milliseconds(250), [] { return g_publish_count >= g_acquire_count; }))
    g_acquire_count = g_publish_count;  // se perdió la cuenta: se usa la última
  if (g_publish_count > g_acquire_count + 3) g_acquire_count = g_publish_count;
  if (!g_acquire_count || !g_publish_count) return nullptr;
  const Published p = g_published[(g_acquire_count - 1) % kImages];
  if (p.image < 0) return nullptr;
  if (FAILED(queue->Wait(g_fence.Get(), p.value))) return nullptr;
  ten_bits = g_images[p.image].ten_bits;
  return g_images[p.image].resource.Get();
}

void Shutdown(plume::RenderDevice* device) {
  std::lock_guard lock(g_mutex);
  auto* dev = static_cast<plume::VulkanDevice*>(device);
  for (SharedImage& s : g_images) {
    s.resource.Detach();  // D3D12 aún puede estar usándola: se libera con su dispositivo
    Release(dev, s);
  }
  if (g_semaphore) vkDestroySemaphore(dev->vk, g_semaphore, nullptr);
  g_semaphore = VK_NULL_HANDLE;
  g_fence.Detach();
  g_d3d.Reset();
  g_failed = true;
}

}  // namespace ac6::vk::present
