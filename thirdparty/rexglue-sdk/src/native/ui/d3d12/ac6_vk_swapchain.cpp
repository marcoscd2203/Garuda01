// AC6Recomp: ver ac6_vk_swapchain.h. Código propio.

#include <native/ui/d3d12/ac6_vk_swapchain.h>

#include <algorithm>
#include <bit>
#include <cstring>
#include <utility>
#include <vector>

#include <wrl/client.h>

#include <rex/logging.h>

#ifndef VK_NO_PROTOTYPES
#define VK_NO_PROTOTYPES
#endif
#ifndef VK_USE_PLATFORM_WIN32_KHR
#define VK_USE_PLATFORM_WIN32_KHR
#endif
#include <vulkan/vulkan.h>

namespace rex::ui::d3d12 {

using Microsoft::WRL::ComPtr;

#define AC6_INSTANCE_FUNCTIONS(X)            \
  X(DestroyInstance)                         \
  X(EnumeratePhysicalDevices)                \
  X(GetPhysicalDeviceProperties2)            \
  X(GetPhysicalDeviceFeatures2)              \
  X(GetPhysicalDeviceQueueFamilyProperties)  \
  X(EnumerateDeviceExtensionProperties)      \
  X(CreateDevice)                            \
  X(GetDeviceProcAddr)                       \
  X(CreateWin32SurfaceKHR)                   \
  X(DestroySurfaceKHR)                       \
  X(GetPhysicalDeviceSurfaceSupportKHR)      \
  X(GetPhysicalDeviceSurfaceCapabilitiesKHR) \
  X(GetPhysicalDeviceSurfaceFormatsKHR)      \
  X(GetPhysicalDeviceSurfacePresentModesKHR)
#define AC6_DEVICE_FUNCTIONS(X)        \
  X(DestroyDevice)                     \
  X(GetDeviceQueue)                    \
  X(DeviceWaitIdle)                    \
  X(QueueSubmit)                       \
  X(CreateCommandPool)                 \
  X(DestroyCommandPool)                \
  X(AllocateCommandBuffers)            \
  X(ResetCommandBuffer)                \
  X(BeginCommandBuffer)                \
  X(EndCommandBuffer)                  \
  X(CmdPipelineBarrier)                \
  X(CmdBlitImage)                      \
  X(CreateFence)                       \
  X(DestroyFence)                      \
  X(WaitForFences)                     \
  X(ResetFences)                       \
  X(CreateSemaphore)                   \
  X(DestroySemaphore)                  \
  X(ImportSemaphoreWin32HandleKHR)     \
  X(CreateImage)                       \
  X(DestroyImage)                      \
  X(GetImageMemoryRequirements)        \
  X(GetMemoryWin32HandlePropertiesKHR) \
  X(AllocateMemory)                    \
  X(FreeMemory)                        \
  X(BindImageMemory)                   \
  X(CreateSwapchainKHR)                \
  X(DestroySwapchainKHR)               \
  X(GetSwapchainImagesKHR)             \
  X(AcquireNextImageKHR)               \
  X(QueuePresentKHR)

struct Ac6VkSwapchain::Impl {
#define X(n) PFN_vk##n n = nullptr;
  AC6_INSTANCE_FUNCTIONS(X)
  AC6_DEVICE_FUNCTIONS(X)
#undef X
  PFN_vkWaitForPresentKHR WaitForPresentKHR = nullptr;

  ComPtr<ID3D12Device> d3d;
  ComPtr<ID3D12Fence> fence;
  UINT64 fence_value = 0;
  VkInstance instance = VK_NULL_HANDLE;
  VkPhysicalDevice physical = VK_NULL_HANDLE;
  VkDevice device = VK_NULL_HANDLE;
  VkQueue queue = VK_NULL_HANDLE;
  uint32_t family = 0;
  VkSurfaceKHR surface = VK_NULL_HANDLE;
  VkSemaphore d3d_done = VK_NULL_HANDLE;
  VkCommandPool pool = VK_NULL_HANDLE;

  struct Slot {
    ComPtr<ID3D12Resource> resource;
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    VkFence fence = VK_NULL_HANDLE;
    VkSemaphore acquired = VK_NULL_HANDLE;
  } slots[kBuffers];
  uint32_t index = 0;
  uint32_t width = 0, height = 0;

  VkSwapchainKHR swapchain = VK_NULL_HANDLE;
  VkExtent2D extent{};
  VkPresentModeKHR mode = VK_PRESENT_MODE_MAX_ENUM_KHR;
  std::vector<VkPresentModeKHR> modes;
  std::vector<VkImage> images;
  std::vector<VkSemaphore> rendered;
  bool dirty = true;
  uint64_t present_id = 0, first_id = 0;  // first_id: último de los swapchains anteriores
  int wait_timeouts = 0;
  bool device_lost = false;

  bool Init(HWND hwnd);
  void ReleaseImages();
  void ReleaseSwapchain();
  bool CreateSlot(Slot& s, DXGI_FORMAT format);
  VkPresentModeKHR Pick(const std::string& sync, bool tearing);
  bool CreateSwapchain(VkPresentModeKHR wanted);
  void Destroy();
};

bool Ac6VkSwapchain::Impl::Init(HWND hwnd) {
  HMODULE dll = LoadLibraryExW(L"vulkan-1.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
  if (!dll) return false;
  auto get = PFN_vkGetInstanceProcAddr(GetProcAddress(dll, "vkGetInstanceProcAddr"));
  auto create = get ? PFN_vkCreateInstance(get(nullptr, "vkCreateInstance")) : nullptr;
  if (!create) return false;
  VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
  app.pApplicationName = "Garuda";
  app.apiVersion = VK_API_VERSION_1_1;
  const char* instance_ext[] = {VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_WIN32_SURFACE_EXTENSION_NAME};
  VkInstanceCreateInfo ii{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
  ii.pApplicationInfo = &app;
  ii.enabledExtensionCount = 2;
  ii.ppEnabledExtensionNames = instance_ext;
  if (create(&ii, nullptr, &instance) != VK_SUCCESS) return false;
  bool all = true;
#define X(n) all = (n = PFN_vk##n(get(instance, "vk" #n))) != nullptr && all;
  AC6_INSTANCE_FUNCTIONS(X)
#undef X
  if (!all) return false;

  // La misma tarjeta que usa D3D12.
  const LUID luid = d3d->GetAdapterLuid();
  uint32_t n = 0;
  EnumeratePhysicalDevices(instance, &n, nullptr);
  std::vector<VkPhysicalDevice> devices(n);
  EnumeratePhysicalDevices(instance, &n, devices.data());
  for (VkPhysicalDevice d : devices) {
    VkPhysicalDeviceIDProperties id{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES};
    VkPhysicalDeviceProperties2 p{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &id};
    GetPhysicalDeviceProperties2(d, &p);
    if (p.properties.apiVersion >= VK_API_VERSION_1_1 && id.deviceLUIDValid &&
        !std::memcmp(id.deviceLUID, &luid, sizeof(luid))) {
      physical = d;
      break;
    }
  }
  if (!physical) return false;

  VkWin32SurfaceCreateInfoKHR si{VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR};
  si.hinstance = GetModuleHandleW(nullptr);
  si.hwnd = hwnd;
  if (CreateWin32SurfaceKHR(instance, &si, nullptr, &surface) != VK_SUCCESS) return false;

  GetPhysicalDeviceQueueFamilyProperties(physical, &n, nullptr);
  std::vector<VkQueueFamilyProperties> families(n);
  GetPhysicalDeviceQueueFamilyProperties(physical, &n, families.data());
  family = UINT32_MAX;
  for (uint32_t i = 0; i < n && family == UINT32_MAX; ++i) {
    VkBool32 supported = VK_FALSE;
    GetPhysicalDeviceSurfaceSupportKHR(physical, i, surface, &supported);
    if (supported && (families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT)) family = i;
  }
  if (family == UINT32_MAX) return false;
  GetPhysicalDeviceSurfacePresentModesKHR(physical, surface, &n, nullptr);
  modes.resize(n);
  GetPhysicalDeviceSurfacePresentModesKHR(physical, surface, &n, modes.data());

  EnumerateDeviceExtensionProperties(physical, nullptr, &n, nullptr);
  std::vector<VkExtensionProperties> available(n);
  EnumerateDeviceExtensionProperties(physical, nullptr, &n, available.data());
  auto has = [&](const char* name) {
    return std::any_of(available.begin(), available.end(), [&](const VkExtensionProperties& e) {
      return !std::strcmp(e.extensionName, name);
    });
  };
  std::vector<const char*> ext = {VK_KHR_SWAPCHAIN_EXTENSION_NAME,
                                  VK_KHR_EXTERNAL_MEMORY_WIN32_EXTENSION_NAME,
                                  VK_KHR_EXTERNAL_SEMAPHORE_WIN32_EXTENSION_NAME};
  for (const char* e : ext)
    if (!has(e)) return false;
  VkPhysicalDevicePresentWaitFeaturesKHR wait{
      VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_WAIT_FEATURES_KHR};
  VkPhysicalDevicePresentIdFeaturesKHR ids{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_ID_FEATURES_KHR,
                                           &wait};
  bool present_wait = false;
  if (has(VK_KHR_PRESENT_ID_EXTENSION_NAME) && has(VK_KHR_PRESENT_WAIT_EXTENSION_NAME)) {
    VkPhysicalDeviceFeatures2 f{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &ids};
    GetPhysicalDeviceFeatures2(physical, &f);
    present_wait = ids.presentId && wait.presentWait;
  }
  if (present_wait) {
    ext.push_back(VK_KHR_PRESENT_ID_EXTENSION_NAME);
    ext.push_back(VK_KHR_PRESENT_WAIT_EXTENSION_NAME);
  }
  const float priority = 1.0f;
  VkDeviceQueueCreateInfo qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
  qi.queueFamilyIndex = family;
  qi.queueCount = 1;
  qi.pQueuePriorities = &priority;
  VkDeviceCreateInfo di{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
  di.pNext = present_wait ? &ids : nullptr;
  di.queueCreateInfoCount = 1;
  di.pQueueCreateInfos = &qi;
  di.enabledExtensionCount = uint32_t(ext.size());
  di.ppEnabledExtensionNames = ext.data();
  if (CreateDevice(physical, &di, nullptr, &device) != VK_SUCCESS) return false;
#define X(n) all = (n = PFN_vk##n(GetDeviceProcAddr(device, "vk" #n))) != nullptr && all;
  AC6_DEVICE_FUNCTIONS(X)
#undef X
  if (!all) return false;
  if (present_wait)
    WaitForPresentKHR = PFN_vkWaitForPresentKHR(GetDeviceProcAddr(device, "vkWaitForPresentKHR"));
  GetDeviceQueue(device, family, 0, &queue);

  // Barrera compartida: Vulkan espera a que D3D12 termine de componer.
  HANDLE handle = nullptr;
  VkSemaphoreCreateInfo semaphore{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
  if (FAILED(d3d->CreateFence(0, D3D12_FENCE_FLAG_SHARED, IID_PPV_ARGS(&fence))) ||
      FAILED(d3d->CreateSharedHandle(fence.Get(), nullptr, GENERIC_ALL, nullptr, &handle)))
    return false;
  bool ok = CreateSemaphore(device, &semaphore, nullptr, &d3d_done) == VK_SUCCESS;
  if (ok) {
    VkImportSemaphoreWin32HandleInfoKHR import{
        VK_STRUCTURE_TYPE_IMPORT_SEMAPHORE_WIN32_HANDLE_INFO_KHR};
    import.semaphore = d3d_done;
    import.handleType = VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_D3D12_FENCE_BIT;
    import.handle = handle;
    ok = ImportSemaphoreWin32HandleKHR(device, &import) == VK_SUCCESS;
  }
  CloseHandle(handle);
  if (!ok) return false;

  VkCommandPoolCreateInfo pi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
  pi.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
  pi.queueFamilyIndex = family;
  if (CreateCommandPool(device, &pi, nullptr, &pool) != VK_SUCCESS) return false;
  for (Slot& s : slots) {
    VkCommandBufferAllocateInfo ci{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    ci.commandPool = pool;
    ci.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    ci.commandBufferCount = 1;
    VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    fi.flags = VK_FENCE_CREATE_SIGNALED_BIT;
    if (AllocateCommandBuffers(device, &ci, &s.cmd) != VK_SUCCESS ||
        CreateFence(device, &fi, nullptr, &s.fence) != VK_SUCCESS ||
        CreateSemaphore(device, &semaphore, nullptr, &s.acquired) != VK_SUCCESS)
      return false;
  }
  return true;
}

void Ac6VkSwapchain::Impl::ReleaseImages() {
  for (Slot& s : slots) {
    if (s.image) DestroyImage(device, s.image, nullptr);
    if (s.memory) FreeMemory(device, s.memory, nullptr);
    s.image = VK_NULL_HANDLE;
    s.memory = VK_NULL_HANDLE;
    s.resource.Reset();
  }
}

void Ac6VkSwapchain::Impl::ReleaseSwapchain() {
  for (VkSemaphore s : rendered) DestroySemaphore(device, s, nullptr);
  rendered.clear();
  images.clear();
  if (swapchain) DestroySwapchainKHR(device, swapchain, nullptr);
  swapchain = VK_NULL_HANDLE;
}

void Ac6VkSwapchain::Impl::Destroy() {
  if (device && pool) {  // con todas las funciones cargadas
    DeviceWaitIdle(device);
    ReleaseSwapchain();
    ReleaseImages();
    for (Slot& s : slots) {
      if (s.fence) DestroyFence(device, s.fence, nullptr);
      if (s.acquired) DestroySemaphore(device, s.acquired, nullptr);
    }
    DestroyCommandPool(device, pool, nullptr);
  }
  if (d3d_done && DestroySemaphore) DestroySemaphore(device, d3d_done, nullptr);
  if (device && DestroyDevice) DestroyDevice(device, nullptr);
  if (surface && DestroySurfaceKHR) DestroySurfaceKHR(instance, surface, nullptr);
  if (instance && DestroyInstance) DestroyInstance(instance, nullptr);
}

bool Ac6VkSwapchain::Impl::CreateSlot(Slot& s, DXGI_FORMAT format) {
  D3D12_HEAP_PROPERTIES heap{};
  heap.Type = D3D12_HEAP_TYPE_DEFAULT;
  D3D12_RESOURCE_DESC desc{};
  desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
  desc.Width = width;
  desc.Height = height;
  desc.DepthOrArraySize = 1;
  desc.MipLevels = 1;
  desc.Format = format;
  desc.SampleDesc.Count = 1;
  desc.Flags =
      D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET | D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS;
  HANDLE handle = nullptr;
  if (FAILED(d3d->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_SHARED, &desc,
                                          D3D12_RESOURCE_STATE_COMMON, nullptr,
                                          IID_PPV_ARGS(&s.resource))) ||
      FAILED(d3d->CreateSharedHandle(s.resource.Get(), nullptr, GENERIC_ALL, nullptr, &handle)))
    return false;
  VkExternalMemoryImageCreateInfo external{VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO};
  external.handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_D3D12_RESOURCE_BIT;
  VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, &external};
  info.imageType = VK_IMAGE_TYPE_2D;
  info.format = VK_FORMAT_B8G8R8A8_UNORM;
  info.extent = {width, height, 1};
  info.mipLevels = 1;
  info.arrayLayers = 1;
  info.samples = VK_SAMPLE_COUNT_1_BIT;
  info.usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
  VkMemoryWin32HandlePropertiesKHR props{VK_STRUCTURE_TYPE_MEMORY_WIN32_HANDLE_PROPERTIES_KHR};
  bool ok = CreateImage(device, &info, nullptr, &s.image) == VK_SUCCESS &&
            GetMemoryWin32HandlePropertiesKHR(
                device, VK_EXTERNAL_MEMORY_HANDLE_TYPE_D3D12_RESOURCE_BIT, handle, &props) == VK_SUCCESS;
  if (ok) {
    VkMemoryRequirements req;
    GetImageMemoryRequirements(device, s.image, &req);
    const uint32_t both = props.memoryTypeBits & req.memoryTypeBits;
    const uint32_t bits = both ? both : props.memoryTypeBits;
    VkImportMemoryWin32HandleInfoKHR import{VK_STRUCTURE_TYPE_IMPORT_MEMORY_WIN32_HANDLE_INFO_KHR};
    import.handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_D3D12_RESOURCE_BIT;
    import.handle = handle;
    VkMemoryDedicatedAllocateInfo dedicated{VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO, &import};
    dedicated.image = s.image;
    VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, &dedicated};
    alloc.allocationSize = req.size;
    alloc.memoryTypeIndex = uint32_t(std::countr_zero(bits));
    ok = bits && AllocateMemory(device, &alloc, nullptr, &s.memory) == VK_SUCCESS &&
         BindImageMemory(device, s.image, s.memory, 0) == VK_SUCCESS;
  }
  CloseHandle(handle);
  return ok;
}

VkPresentModeKHR Ac6VkSwapchain::Impl::Pick(const std::string& sync, bool tearing) {
  auto has = [&](VkPresentModeKHR m) { return std::find(modes.begin(), modes.end(), m) != modes.end(); };
  if (sync == "fifo") return VK_PRESENT_MODE_FIFO_KHR;
  if (sync == "adaptativo")
    return tearing && has(VK_PRESENT_MODE_FIFO_RELAXED_KHR) ? VK_PRESENT_MODE_FIFO_RELAXED_KHR
                                                            : VK_PRESENT_MODE_FIFO_KHR;
  const bool immediate = has(VK_PRESENT_MODE_IMMEDIATE_KHR);
  if (sync != "mailbox" && tearing && immediate) return VK_PRESENT_MODE_IMMEDIATE_KHR;
  if (has(VK_PRESENT_MODE_MAILBOX_KHR)) return VK_PRESENT_MODE_MAILBOX_KHR;
  return sync != "mailbox" && immediate ? VK_PRESENT_MODE_IMMEDIATE_KHR : VK_PRESENT_MODE_FIFO_KHR;
}

bool Ac6VkSwapchain::Impl::CreateSwapchain(VkPresentModeKHR wanted) {
  VkSurfaceCapabilitiesKHR caps{};
  if (GetPhysicalDeviceSurfaceCapabilitiesKHR(physical, surface, &caps) != VK_SUCCESS) return false;
  VkExtent2D size = caps.currentExtent;
  if (size.width == UINT32_MAX) size = {width, height};
  if (!size.width || !size.height) return false;  // minimizada
  if (!(caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT)) return false;
  uint32_t n = 0;
  GetPhysicalDeviceSurfaceFormatsKHR(physical, surface, &n, nullptr);
  std::vector<VkSurfaceFormatKHR> formats(n);
  GetPhysicalDeviceSurfaceFormatsKHR(physical, surface, &n, formats.data());
  // UNORM: la imagen ya está en sRGB y no hay que convertirla.
  const VkSurfaceFormatKHR* pick = nullptr;
  for (VkFormat f : {VK_FORMAT_B8G8R8A8_UNORM, VK_FORMAT_R8G8B8A8_UNORM})
    for (const auto& have : formats)
      if (!pick && have.format == f && have.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR)
        pick = &have;
  if (!pick) return false;

  DeviceWaitIdle(device);
  VkSwapchainCreateInfoKHR ci{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
  ci.surface = surface;
  ci.minImageCount = std::max(3u, caps.minImageCount);
  if (caps.maxImageCount) ci.minImageCount = std::min(ci.minImageCount, caps.maxImageCount);
  ci.imageFormat = pick->format;
  ci.imageColorSpace = pick->colorSpace;
  ci.imageExtent = size;
  ci.imageArrayLayers = 1;
  ci.imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT;
  ci.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
  ci.preTransform = caps.currentTransform;
  ci.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
  ci.presentMode = wanted;
  ci.clipped = VK_TRUE;
  ci.oldSwapchain = swapchain;
  VkSwapchainKHR created = VK_NULL_HANDLE;
  const VkResult result = CreateSwapchainKHR(device, &ci, nullptr, &created);
  ReleaseSwapchain();  // el anterior queda retirado aunque la creación falle
  if (result != VK_SUCCESS) {
    REXLOG_ERROR("AC6 presentación Vulkan: no se pudo crear el swapchain ({})", int(result));
    return false;
  }
  swapchain = created;
  const bool log = mode != wanted || extent.width != size.width || extent.height != size.height;
  extent = size;
  mode = wanted;
  first_id = present_id;
  wait_timeouts = 0;
  GetSwapchainImagesKHR(device, swapchain, &n, nullptr);
  images.resize(n);
  GetSwapchainImagesKHR(device, swapchain, &n, images.data());
  for (uint32_t i = 0; i < n; ++i) {
    VkSemaphoreCreateInfo si{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    VkSemaphore s = VK_NULL_HANDLE;
    if (CreateSemaphore(device, &si, nullptr, &s) != VK_SUCCESS) {
      ReleaseSwapchain();
      return false;
    }
    rendered.push_back(s);
  }
  // Nivel error: es el único que se escribe en modo rendimiento.
  if (log)
    REXLOG_ERROR("AC6 presentación: Vulkan, {}x{}, {} imágenes, modo {}", size.width, size.height, n,
                 wanted == VK_PRESENT_MODE_IMMEDIATE_KHR      ? "inmediato"
                 : wanted == VK_PRESENT_MODE_MAILBOX_KHR      ? "mailbox"
                 : wanted == VK_PRESENT_MODE_FIFO_RELAXED_KHR ? "adaptativo"
                                                              : "fifo");
  dirty = false;
  return true;
}

Ac6VkSwapchain::Ac6VkSwapchain(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
Ac6VkSwapchain::~Ac6VkSwapchain() { impl_->Destroy(); }
ID3D12Resource* Ac6VkSwapchain::buffer(uint32_t i) const { return impl_->slots[i].resource.Get(); }

std::unique_ptr<Ac6VkSwapchain> Ac6VkSwapchain::Create(ID3D12Device* device, HWND hwnd) {
  auto impl = std::make_unique<Impl>();
  impl->d3d = device;
  const bool ok = impl->Init(hwnd);
  std::unique_ptr<Ac6VkSwapchain> out(new Ac6VkSwapchain(std::move(impl)));
  if (!ok) {
    REXLOG_ERROR("AC6 presentación: Vulkan no disponible; se usa D3D12");
    return nullptr;
  }
  return out;
}

bool Ac6VkSwapchain::Resize(uint32_t width, uint32_t height, DXGI_FORMAT format) {
  Impl& r = *impl_;
  r.DeviceWaitIdle(r.device);
  r.ReleaseImages();
  r.width = width;
  r.height = height;
  r.dirty = true;
  for (Impl::Slot& s : r.slots)
    if (!r.CreateSlot(s, format)) {
      REXLOG_ERROR("AC6 presentación Vulkan: no se pudo compartir la imagen {}x{}", width, height);
      return false;
    }
  return true;
}

uint32_t Ac6VkSwapchain::BeginFrame(uint32_t max_latency) {
  Impl& r = *impl_;
  if (r.WaitForFences(r.device, 1, &r.slots[r.index].fence, VK_TRUE, 2000000000ull) != VK_SUCCESS) {
    REXLOG_ERROR("AC6 presentación Vulkan: la copia anterior no terminó");
    r.device_lost = true;
  }
  const bool fifo =
      r.mode == VK_PRESENT_MODE_FIFO_KHR || r.mode == VK_PRESENT_MODE_FIFO_RELAXED_KHR;
  if (fifo && r.WaitForPresentKHR && r.swapchain && !r.dirty && r.wait_timeouts < 3 &&
      r.present_id >= r.first_id + max_latency) {
    // Con VSync, que no se acumulen cuadros en la cola del monitor.
    const VkResult w = r.WaitForPresentKHR(r.device, r.swapchain, r.present_id - (max_latency - 1),
                                           100000000ull);
    r.wait_timeouts = w == VK_TIMEOUT ? r.wait_timeouts + 1 : 0;  // oculta o tapada: no insistir
  } else if (!fifo && max_latency < kBuffers) {
    // Sin VSync: el límite es de cuadros sin terminar en la GPU.
    Impl::Slot& previous = r.slots[(r.index + kBuffers - max_latency) % kBuffers];
    r.WaitForFences(r.device, 1, &previous.fence, VK_TRUE, 100000000ull);
  }
  return r.index;
}

bool Ac6VkSwapchain::Present(ID3D12CommandQueue* d3d_queue, const std::string& sync,
                             bool allow_tearing, bool& lost) {
  Impl& r = *impl_;
  lost = r.device_lost;
  if (lost) return false;
  const VkPresentModeKHR wanted = r.Pick(sync, allow_tearing);
  if ((r.dirty || !r.swapchain || wanted != r.mode) && !r.CreateSwapchain(wanted)) return false;
  Impl::Slot& s = r.slots[r.index];
  uint32_t image = 0;
  VkResult result = r.AcquireNextImageKHR(r.device, r.swapchain, 1000000000ull, s.acquired,
                                          VK_NULL_HANDLE, &image);
  if (result == VK_ERROR_OUT_OF_DATE_KHR) {
    if (!r.CreateSwapchain(wanted)) return false;
    result = r.AcquireNextImageKHR(r.device, r.swapchain, 1000000000ull, s.acquired, VK_NULL_HANDLE,
                                   &image);
  }
  if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR) {
    lost = r.device_lost = result == VK_ERROR_DEVICE_LOST || result == VK_ERROR_SURFACE_LOST_KHR;
    if (lost) REXLOG_ERROR("AC6 presentación Vulkan: se perdió la pantalla ({})", int(result));
    r.dirty = result == VK_ERROR_OUT_OF_DATE_KHR;
    return false;
  }
  if (result == VK_SUBOPTIMAL_KHR) r.dirty = true;

  const UINT64 value = ++r.fence_value;
  d3d_queue->Signal(r.fence.Get(), value);

  r.ResetCommandBuffer(s.cmd, 0);
  VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
  begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  r.BeginCommandBuffer(s.cmd, &begin);
  VkImageMemoryBarrier b[2] = {};
  for (auto& x : b) {
    x.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    x.srcQueueFamilyIndex = x.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    x.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
  }
  b[0].image = s.image;
  b[0].oldLayout = VK_IMAGE_LAYOUT_GENERAL;
  b[0].newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
  b[0].srcQueueFamilyIndex = VK_QUEUE_FAMILY_EXTERNAL;
  b[0].dstQueueFamilyIndex = r.family;
  b[0].dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
  b[1].image = r.images[image];
  b[1].oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  b[1].newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
  b[1].dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
  r.CmdPipelineBarrier(s.cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0,
                       nullptr, 0, nullptr, 2, b);
  VkImageBlit blit{};
  blit.srcSubresource = blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
  blit.srcOffsets[1] = {int32_t(r.width), int32_t(r.height), 1};
  blit.dstOffsets[1] = {int32_t(r.extent.width), int32_t(r.extent.height), 1};
  const bool same = r.width == r.extent.width && r.height == r.extent.height;
  r.CmdBlitImage(s.cmd, s.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, r.images[image],
                 VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit,
                 same ? VK_FILTER_NEAREST : VK_FILTER_LINEAR);
  b[0].oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
  b[0].newLayout = VK_IMAGE_LAYOUT_GENERAL;
  std::swap(b[0].srcQueueFamilyIndex, b[0].dstQueueFamilyIndex);
  b[0].srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
  b[0].dstAccessMask = 0;
  b[1].oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
  b[1].newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
  b[1].srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
  b[1].dstAccessMask = 0;
  r.CmdPipelineBarrier(s.cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0,
                       0, nullptr, 0, nullptr, 2, b);
  r.EndCommandBuffer(s.cmd);

  const VkSemaphore waits[2] = {s.acquired, r.d3d_done};
  const VkPipelineStageFlags stages[2] = {VK_PIPELINE_STAGE_TRANSFER_BIT,
                                          VK_PIPELINE_STAGE_TRANSFER_BIT};
  const uint64_t wait_values[2] = {0, value};
  const uint64_t signal_value = 0;
  VkD3D12FenceSubmitInfoKHR values{VK_STRUCTURE_TYPE_D3D12_FENCE_SUBMIT_INFO_KHR};
  values.waitSemaphoreValuesCount = 2;
  values.pWaitSemaphoreValues = wait_values;
  values.signalSemaphoreValuesCount = 1;
  values.pSignalSemaphoreValues = &signal_value;
  VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO, &values};
  submit.waitSemaphoreCount = 2;
  submit.pWaitSemaphores = waits;
  submit.pWaitDstStageMask = stages;
  submit.commandBufferCount = 1;
  submit.pCommandBuffers = &s.cmd;
  submit.signalSemaphoreCount = 1;
  submit.pSignalSemaphores = &r.rendered[image];
  r.ResetFences(r.device, 1, &s.fence);
  result = r.QueueSubmit(r.queue, 1, &submit, s.fence);
  if (result != VK_SUCCESS) {
    REXLOG_ERROR("AC6 presentación Vulkan: fallo al enviar la copia ({})", int(result));
    lost = r.device_lost = true;
    return false;
  }
  r.index = (r.index + 1) % kBuffers;

  const uint64_t id = r.present_id + 1;
  VkPresentIdKHR ids{VK_STRUCTURE_TYPE_PRESENT_ID_KHR};
  ids.swapchainCount = 1;
  ids.pPresentIds = &id;
  VkPresentInfoKHR present{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
  present.pNext = r.WaitForPresentKHR ? &ids : nullptr;
  present.waitSemaphoreCount = 1;
  present.pWaitSemaphores = &r.rendered[image];
  present.swapchainCount = 1;
  present.pSwapchains = &r.swapchain;
  present.pImageIndices = &image;
  result = r.QueuePresentKHR(r.queue, &present);
  const bool presented = result == VK_SUCCESS || result == VK_SUBOPTIMAL_KHR;
  if (presented) r.present_id = id;
  if (result != VK_SUCCESS) r.dirty = true;
  lost = r.device_lost = result == VK_ERROR_DEVICE_LOST || result == VK_ERROR_SURFACE_LOST_KHR;
  if (lost) REXLOG_ERROR("AC6 presentación Vulkan: se perdió la pantalla ({})", int(result));
  return presented;
}

}  // namespace rex::ui::d3d12
