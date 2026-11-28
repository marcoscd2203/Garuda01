// AC6Recomp: ver ac6_vk_swapchain.h. Código propio.

#include <native/ui/d3d12/ac6_vk_swapchain.h>

#include <atomic>
#include <chrono>
#include <mutex>
#include <thread>
#include <string>
#include <vector>
#include <rex/cvar.h>
#include <rex/graphics/ac6_reflex.h>
#include <algorithm>
#include <bit>
#include <cstring>
#include <utility>
#include <vector>

#include <wrl/client.h>

#include <rex/logging.h>
#include <native/ui/ac6_vk_compose.h>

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
  X(GetPhysicalDeviceSurfacePresentModesKHR) \
  X(GetPhysicalDeviceMemoryProperties)
#define AC6_DEVICE_FUNCTIONS(X)        \
  X(DestroyDevice)                     \
  X(GetDeviceQueue)                    \
  X(DeviceWaitIdle)                    \
  X(QueueSubmit)                       \
  X(QueueWaitIdle)                     \
  X(CreateCommandPool)                 \
  X(DestroyCommandPool)                \
  X(AllocateCommandBuffers)            \
  X(ResetCommandBuffer)                \
  X(BeginCommandBuffer)                \
  X(EndCommandBuffer)                  \
  X(CmdPipelineBarrier)                \
  X(CmdBlitImage)                      \
  X(CmdClearColorImage)                \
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

REXCVAR_DEFINE_BOOL(ac6_reflex_log, false, "UI/D3D12", "AC6Recomp (pruebas): registra la latencia de Reflex");
REXCVAR_DEFINE_BOOL(ac6_present_shared, true, "UI/D3D12",
                    "E5: el swapchain va en el dispositivo Vulkan del juego (sin dispositivo aparte ni relevo por la "
                    "cola D3D12 en los cuadros que compone Vulkan). false: dispositivo propio, como antes")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);
REXCVAR_DEFINE_STRING(ac6_reflex, "off", "UI/D3D12",
                      "NVIDIA Reflex con la presentación Vulkan: off, on o boost")
    .allowed({"off", "on", "boost"});

struct Ac6VkSwapchain::Impl {
#define X(n) PFN_vk##n n = nullptr;
  AC6_INSTANCE_FUNCTIONS(X)
  AC6_DEVICE_FUNCTIONS(X)
#undef X
  PFN_vkWaitForPresentKHR WaitForPresentKHR = nullptr;
  // Reflex (VK_NV_low_latency2).
  PFN_vkSetLatencySleepModeNV SetLatencySleepModeNV = nullptr;
  PFN_vkLatencySleepNV LatencySleepNV = nullptr;
  PFN_vkSetLatencyMarkerNV SetLatencyMarkerNV = nullptr;
  PFN_vkGetLatencyTimingsNV GetLatencyTimingsNV = nullptr;
  PFN_vkWaitSemaphoresKHR WaitSemaphoresKHR = nullptr;
  VkSemaphore sleep_semaphore = VK_NULL_HANDLE;
  uint64_t sleep_value = 0;
  bool reflex_supported = false;
  std::string reflex_mode;  // la aplicada al swapchain
  std::vector<uint64_t> ids;  // presentaciones del swapchain, para limitar la cola
  std::chrono::steady_clock::time_point last_log{};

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
  // E5: en el dispositivo de plume (no es dueño de la instancia, el dispositivo ni la cola).
  bool shared = false;
  std::mutex* queue_mutex = nullptr;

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
  bool InitShared(HWND hwnd);
  bool InitCommon(HWND hwnd, bool present_wait, bool reflex);
  void Idle();
  VkResult Submit(const VkSubmitInfo& submit, VkFence fence);
  VkResult QueuePresent(const VkPresentInfoKHR& present);
  void ReleaseImages();
  void ReleaseSwapchain();
  bool CreateSlot(Slot& s, DXGI_FORMAT format);
  bool CreateNativeSlot(Slot& s);
  bool ClearNativeSlots();
  VkPresentModeKHR Pick(const std::string& sync, bool tearing);
  bool CreateSwapchain(VkPresentModeKHR wanted);
  void Destroy();
  void Marker(uint64_t id, VkLatencyMarkerNV marker);
  void UpdateReflex();
  void BeginReflexFrame(uint64_t frame);
};

namespace {
// Protege el swapchain y los marcadores entre el hilo del juego y el que presenta.
std::mutex g_reflex_mutex;
Ac6VkSwapchain::Impl* g_reflex = nullptr;
std::atomic<int> g_reflex_sleeping{0};
// E5: el swapchain en el dispositivo de plume se suelta antes de que el renderer lo destruya (al cerrar, el
// presentador aún existe). Orden de cerrojos: g_shared_mutex y luego g_reflex_mutex.
std::mutex g_shared_mutex;
Ac6VkSwapchain::Impl* g_shared = nullptr;
bool g_shared_dead = false;
void ReleaseSharedBeforeDevice();

void ReflexBeginFrame(uint64_t frame) {
  g_reflex_sleeping.fetch_add(1);
  Ac6VkSwapchain::Impl* impl = nullptr;
  {
    std::lock_guard lock(g_reflex_mutex);
    impl = g_reflex;
  }
  if (impl) impl->BeginReflexFrame(frame);
  g_reflex_sleeping.fetch_sub(1);
}
}  // namespace

namespace {
void ReleaseSharedBeforeDevice() {
  std::lock_guard lock(g_shared_mutex);
  if (g_shared) g_shared->Destroy();
  g_shared_dead = true;
}
}  // namespace

// Con el mutex tomado.
void Ac6VkSwapchain::Impl::Marker(uint64_t id, VkLatencyMarkerNV marker) {
  if (!swapchain || !reflex_supported) return;
  VkSetLatencyMarkerInfoNV info{VK_STRUCTURE_TYPE_SET_LATENCY_MARKER_INFO_NV};
  info.presentID = id;
  info.marker = marker;
  SetLatencyMarkerNV(device, swapchain, &info);
}

// Con el mutex tomado: aplica la opción al swapchain actual.
void Ac6VkSwapchain::Impl::UpdateReflex() {
  const std::string wanted = REXCVAR_GET(ac6_reflex);
  if (!reflex_supported || !swapchain || reflex_mode == wanted) return;
  VkLatencySleepModeInfoNV info{VK_STRUCTURE_TYPE_LATENCY_SLEEP_MODE_INFO_NV};
  info.lowLatencyMode = wanted != "off";
  info.lowLatencyBoost = wanted == "boost";
  const VkResult result = SetLatencySleepModeNV(device, swapchain, &info);
  reflex_mode = wanted;
  rex::graphics::ac6reflex::low_latency.store(wanted != "off");
  REXLOG_ERROR("AC6 Reflex: {} ({})", wanted, int(result));
}

void Ac6VkSwapchain::Impl::BeginReflexFrame(uint64_t frame) {
  namespace ar = rex::graphics::ac6reflex;
  uint64_t value = 0;
  {
    std::lock_guard lock(g_reflex_mutex);
    if (g_reflex != this || !swapchain || dirty) return;
    const bool off = REXCVAR_GET(ac6_reflex) == "off";
    if (off && !REXCVAR_GET(ac6_reflex_log)) return;
    const uint64_t done = ar::RealId(frame - 1);
    Marker(done, VK_LATENCY_MARKER_SIMULATION_END_NV);
    Marker(done, VK_LATENCY_MARKER_RENDERSUBMIT_START_NV);
    VkLatencySleepInfoNV info{VK_STRUCTURE_TYPE_LATENCY_SLEEP_INFO_NV};
    info.signalSemaphore = sleep_semaphore;
    info.value = off ? 0 : ++sleep_value;
    if (!off && LatencySleepNV(device, swapchain, &info) == VK_SUCCESS) value = info.value;
  }
  const auto t0 = std::chrono::steady_clock::now();
  if (value) {
    VkSemaphoreWaitInfo wait{VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO};
    wait.semaphoreCount = 1;
    wait.pSemaphores = &sleep_semaphore;
    wait.pValues = &value;
    WaitSemaphoresKHR(device, &wait, 50000000ull);
  }
  const double slept =
      std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
  std::lock_guard lock(g_reflex_mutex);
  if (g_reflex != this) return;
  const uint64_t id = ar::RealId(frame);
  Marker(id, VK_LATENCY_MARKER_SIMULATION_START_NV);
  Marker(id, VK_LATENCY_MARKER_INPUT_SAMPLE_NV);
  const auto now = std::chrono::steady_clock::now();
  if (REXCVAR_GET(ac6_reflex_log) && now - last_log > std::chrono::seconds(5) && swapchain) {
    last_log = now;
    VkGetLatencyMarkerInfoNV get{VK_STRUCTURE_TYPE_GET_LATENCY_MARKER_INFO_NV};
    GetLatencyTimingsNV(device, swapchain, &get);
    std::vector<VkLatencyTimingsFrameReportNV> reports(get.timingCount,
                                                       {VK_STRUCTURE_TYPE_LATENCY_TIMINGS_FRAME_REPORT_NV});
    get.pTimings = reports.data();
    GetLatencyTimingsNV(device, swapchain, &get);
    double total = 0;
    int n = 0;
    for (const auto& r : reports) {
      if (!r.inputSampleTimeUs || r.presentEndTimeUs <= r.inputSampleTimeUs || r.presentEndTimeUs - r.inputSampleTimeUs > 500000) continue;
      total += double(r.presentEndTimeUs - r.inputSampleTimeUs) / 1000.0;
      ++n;
    }
    REXLOG_WARN("AC6 Reflex: espera {:.2f} ms; mando a presentación {:.2f} ms ({} cuadros)", slept,
                n ? total / n : 0.0, n);
  }
}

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
  VkPhysicalDeviceTimelineSemaphoreFeaturesKHR timeline{
      VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TIMELINE_SEMAPHORE_FEATURES_KHR};
  bool reflex = present_wait && has(VK_NV_LOW_LATENCY_2_EXTENSION_NAME) &&
                has(VK_KHR_TIMELINE_SEMAPHORE_EXTENSION_NAME);
  if (reflex) {
    VkPhysicalDeviceFeatures2 f{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &timeline};
    GetPhysicalDeviceFeatures2(physical, &f);
    reflex = timeline.timelineSemaphore;
  }
  if (reflex) {
    ext.push_back(VK_NV_LOW_LATENCY_2_EXTENSION_NAME);
    ext.push_back(VK_KHR_TIMELINE_SEMAPHORE_EXTENSION_NAME);
    wait.pNext = &timeline;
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
  GetDeviceQueue(device, family, 0, &queue);
  return InitCommon(hwnd, present_wait, reflex);
}

// E5: el dispositivo, la instancia y una cola de plume (ac6::vk::compose::GetPresentVulkan).
bool Ac6VkSwapchain::Impl::InitShared(HWND hwnd) {
  ac6::vk::compose::PresentVulkan pv;
  if (!ac6::vk::compose::GetPresentVulkan(pv) || !pv.get_instance_proc) return false;
  shared = true;
  auto get = PFN_vkGetInstanceProcAddr(pv.get_instance_proc);
  instance = VkInstance(pv.instance);
  physical = VkPhysicalDevice(pv.physical);
  device = VkDevice(pv.device);
  queue = VkQueue(pv.queue);
  family = pv.family;
  queue_mutex = static_cast<std::mutex*>(pv.queue_mutex);
  bool all = true;
#define X(n) all = (n = PFN_vk##n(get(instance, "vk" #n))) != nullptr && all;
  AC6_INSTANCE_FUNCTIONS(X)
#undef X
  if (!all) return false;
#define X(n) all = (n = PFN_vk##n(GetDeviceProcAddr(device, "vk" #n))) != nullptr && all;
  AC6_DEVICE_FUNCTIONS(X)
#undef X
  if (!all) {
    REXLOG_ERROR("AC6 presentación: al dispositivo del juego le faltan funciones del swapchain o compartidas");
    return false;
  }
  // Las imágenes del presentador D3D12 (camino de reserva) se comparten: tiene que ser la misma tarjeta.
  VkPhysicalDeviceIDProperties id{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES};
  VkPhysicalDeviceProperties2 p{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &id};
  GetPhysicalDeviceProperties2(physical, &p);
  LUID luid{};
  if (d3d) luid = d3d->GetAdapterLuid();  // E5: sin D3D12 no hay nada que compartir
  if (d3d && (!id.deviceLUIDValid || std::memcmp(id.deviceLUID, &luid, sizeof(luid)))) {
    REXLOG_ERROR("AC6 presentación: el dispositivo del juego no es la tarjeta de D3D12");
    return false;
  }
  // Funciones de extensiones: nulas si plume no las activó.
  const bool present_wait = GetDeviceProcAddr(device, "vkWaitForPresentKHR") != nullptr;
  const bool reflex = present_wait && GetDeviceProcAddr(device, "vkSetLatencySleepModeNV") != nullptr;
  return InitCommon(hwnd, present_wait, reflex);
}

bool Ac6VkSwapchain::Impl::InitCommon(HWND hwnd, bool present_wait, bool reflex) {
  if (!surface) {
    VkWin32SurfaceCreateInfoKHR si{VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR};
    si.hinstance = GetModuleHandleW(nullptr);
    si.hwnd = hwnd;
    if (CreateWin32SurfaceKHR(instance, &si, nullptr, &surface) != VK_SUCCESS) return false;
  }
  VkBool32 supported = VK_FALSE;
  GetPhysicalDeviceSurfaceSupportKHR(physical, family, surface, &supported);
  if (!supported) {
    REXLOG_ERROR("AC6 presentación: la cola elegida no puede presentar en la ventana");
    return false;
  }
  if (modes.empty()) {
    uint32_t n = 0;
    GetPhysicalDeviceSurfacePresentModesKHR(physical, surface, &n, nullptr);
    modes.resize(n);
    GetPhysicalDeviceSurfacePresentModesKHR(physical, surface, &n, modes.data());
  }
  if (present_wait)
    WaitForPresentKHR = PFN_vkWaitForPresentKHR(GetDeviceProcAddr(device, "vkWaitForPresentKHR"));
  if (reflex) {
#define X(n) n = PFN_vk##n(GetDeviceProcAddr(device, "vk" #n));
    X(SetLatencySleepModeNV) X(LatencySleepNV) X(SetLatencyMarkerNV) X(GetLatencyTimingsNV) X(WaitSemaphoresKHR)
#undef X
    if (!WaitSemaphoresKHR) WaitSemaphoresKHR = PFN_vkWaitSemaphoresKHR(GetDeviceProcAddr(device, "vkWaitSemaphores"));
    VkSemaphoreTypeCreateInfoKHR type{VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO_KHR};
    type.semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE_KHR;
    VkSemaphoreCreateInfo si{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, &type};
    reflex_supported = SetLatencySleepModeNV && LatencySleepNV && SetLatencyMarkerNV && GetLatencyTimingsNV &&
                       WaitSemaphoresKHR &&
                       CreateSemaphore(device, &si, nullptr, &sleep_semaphore) == VK_SUCCESS;
  }
  if (reflex_supported) {
    std::lock_guard lock(g_reflex_mutex);
    g_reflex = this;
    rex::graphics::ac6reflex::begin_frame.store(&ReflexBeginFrame);
  } else if (REXCVAR_GET(ac6_reflex) != "off") {
    REXLOG_ERROR("AC6 Reflex: esta tarjeta o controlador no lo admite");
  }

  // Barrera compartida: Vulkan espera a que D3D12 termine de componer (E5: sin D3D12, no hay).
  HANDLE handle = nullptr;
  VkSemaphoreCreateInfo semaphore{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
  if (d3d && (FAILED(d3d->CreateFence(0, D3D12_FENCE_FLAG_SHARED, IID_PPV_ARGS(&fence))) ||
              FAILED(d3d->CreateSharedHandle(fence.Get(), nullptr, GENERIC_ALL, nullptr, &handle))))
    return false;
  bool ok = !d3d || CreateSemaphore(device, &semaphore, nullptr, &d3d_done) == VK_SUCCESS;
  if (ok && d3d) {
    VkImportSemaphoreWin32HandleInfoKHR import{
        VK_STRUCTURE_TYPE_IMPORT_SEMAPHORE_WIN32_HANDLE_INFO_KHR};
    import.semaphore = d3d_done;
    import.handleType = VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_D3D12_FENCE_BIT;
    import.handle = handle;
    ok = ImportSemaphoreWin32HandleKHR(device, &import) == VK_SUCCESS;
  }
  if (handle) CloseHandle(handle);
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

// Con el dispositivo de plume no vale vkDeviceWaitIdle (otros hilos envían a sus colas): basta con esta cola.
void Ac6VkSwapchain::Impl::Idle() {
  if (!shared) {
    DeviceWaitIdle(device);
    return;
  }
  std::lock_guard lock(*queue_mutex);
  QueueWaitIdle(queue);
}

VkResult Ac6VkSwapchain::Impl::Submit(const VkSubmitInfo& submit, VkFence fence) {
  if (!queue_mutex) return QueueSubmit(queue, 1, &submit, fence);
  std::lock_guard lock(*queue_mutex);
  return QueueSubmit(queue, 1, &submit, fence);
}

VkResult Ac6VkSwapchain::Impl::QueuePresent(const VkPresentInfoKHR& present) {
  if (!queue_mutex) return QueuePresentKHR(queue, &present);
  std::lock_guard lock(*queue_mutex);
  return QueuePresentKHR(queue, &present);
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
  {
    std::lock_guard lock(g_reflex_mutex);
    if (g_reflex == this) {
      g_reflex = nullptr;
      rex::graphics::ac6reflex::begin_frame.store(nullptr);
    }
  }
  while (g_reflex_sleeping.load()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
  if (sleep_semaphore) DestroySemaphore(device, sleep_semaphore, nullptr);
  if (device && pool) {  // con todas las funciones cargadas
    Idle();
    ReleaseSwapchain();
    ReleaseImages();
    for (Slot& s : slots) {
      if (s.fence) DestroyFence(device, s.fence, nullptr);
      if (s.acquired) DestroySemaphore(device, s.acquired, nullptr);
    }
    DestroyCommandPool(device, pool, nullptr);
  }
  if (d3d_done && DestroySemaphore) DestroySemaphore(device, d3d_done, nullptr);
  if (surface && DestroySurfaceKHR) DestroySurfaceKHR(instance, surface, nullptr);
  if (!shared) {
    if (device && DestroyDevice) DestroyDevice(device, nullptr);
    if (instance && DestroyInstance) DestroyInstance(instance, nullptr);
  }
  device = VK_NULL_HANDLE;
  pool = VK_NULL_HANDLE;
  surface = VK_NULL_HANDLE;
  sleep_semaphore = VK_NULL_HANDLE;
  d3d_done = VK_NULL_HANDLE;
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

// E5 (sin D3D12): búfer propio en memoria de la tarjeta; la composición pinta en él y aquí se copia al swapchain.
bool Ac6VkSwapchain::Impl::CreateNativeSlot(Slot& s) {
  VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
  info.imageType = VK_IMAGE_TYPE_2D;
  info.format = VK_FORMAT_B8G8R8A8_UNORM;
  info.extent = {width, height, 1};
  info.mipLevels = 1;
  info.arrayLayers = 1;
  info.samples = VK_SAMPLE_COUNT_1_BIT;
  info.usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
  if (CreateImage(device, &info, nullptr, &s.image) != VK_SUCCESS) return false;
  VkMemoryRequirements req;
  GetImageMemoryRequirements(device, s.image, &req);
  VkPhysicalDeviceMemoryProperties mp{};
  GetPhysicalDeviceMemoryProperties(physical, &mp);
  uint32_t type = UINT32_MAX;
  for (uint32_t i = 0; i < mp.memoryTypeCount && type == UINT32_MAX; ++i)
    if ((req.memoryTypeBits & (1u << i)) &&
        (mp.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT))
      type = i;
  if (type == UINT32_MAX) return false;
  VkMemoryDedicatedAllocateInfo dedicated{VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO};
  dedicated.image = s.image;
  VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, &dedicated};
  alloc.allocationSize = req.size;
  alloc.memoryTypeIndex = type;
  return AllocateMemory(device, &alloc, nullptr, &s.memory) == VK_SUCCESS &&
         BindImageMemory(device, s.image, s.memory, 0) == VK_SUCCESS;
}

// Los búferes nuevos, en negro y en GENERAL (lo que espera la composición y la copia al swapchain).
bool Ac6VkSwapchain::Impl::ClearNativeSlots() {
  Slot& first = slots[0];
  if (WaitForFences(device, 1, &first.fence, VK_TRUE, 2000000000ull) != VK_SUCCESS) return false;
  ResetCommandBuffer(first.cmd, 0);
  VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
  begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  BeginCommandBuffer(first.cmd, &begin);
  const VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
  for (Slot& s : slots) {
    VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.subresourceRange = range;
    b.image = s.image;
    b.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    b.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    b.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    CmdPipelineBarrier(first.cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr,
                       0, nullptr, 1, &b);
    const VkClearColorValue black{{0.0f, 0.0f, 0.0f, 1.0f}};
    CmdClearColorImage(first.cmd, s.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &black, 1, &range);
    b.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    b.newLayout = VK_IMAGE_LAYOUT_GENERAL;
    b.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    b.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
    CmdPipelineBarrier(first.cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr,
                       0, nullptr, 1, &b);
  }
  EndCommandBuffer(first.cmd);
  VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
  submit.commandBufferCount = 1;
  submit.pCommandBuffers = &first.cmd;
  ResetFences(device, 1, &first.fence);
  if (Submit(submit, first.fence) != VK_SUCCESS) return false;
  return WaitForFences(device, 1, &first.fence, VK_TRUE, 2000000000ull) == VK_SUCCESS;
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

  Idle();
  std::lock_guard reflex_lock(g_reflex_mutex);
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
  VkSwapchainLatencyCreateInfoNV latency{VK_STRUCTURE_TYPE_SWAPCHAIN_LATENCY_CREATE_INFO_NV};
  latency.latencyModeEnable = VK_TRUE;
  if (reflex_supported) ci.pNext = &latency;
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
  ids.clear();
  reflex_mode = "off";  // el de un swapchain nuevo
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
Ac6VkSwapchain::~Ac6VkSwapchain() {
  std::lock_guard lock(g_shared_mutex);
  if (g_shared == impl_.get()) g_shared = nullptr;
  if (!(impl_->shared && g_shared_dead)) impl_->Destroy();
}
ID3D12Resource* Ac6VkSwapchain::buffer(uint32_t i) const { return impl_->slots[i].resource.Get(); }
uint64_t Ac6VkSwapchain::vk_buffer(uint32_t i) const { return uint64_t(impl_->slots[i].image); }

std::unique_ptr<Ac6VkSwapchain> Ac6VkSwapchain::Create(ID3D12Device* device, HWND hwnd) {
  if (REXCVAR_GET(ac6_present_shared) || !device) {
    auto impl = std::make_unique<Impl>();
    impl->d3d = device;
    const bool ok = impl->InitShared(hwnd);
    std::unique_ptr<Ac6VkSwapchain> out(new Ac6VkSwapchain(std::move(impl)));
    if (ok) {
      std::lock_guard lock(g_shared_mutex);
      if (!g_shared_dead) {
        g_shared = out->impl_.get();
        ac6::vk::compose::SetBeforeDeviceDestroyed(&ReleaseSharedBeforeDevice);
        REXLOG_ERROR("AC6 presentación: swapchain en el dispositivo Vulkan del juego");
        return out;
      }
    }
    if (!device) {
      REXLOG_ERROR("AC6 presentación: no se pudo crear el swapchain en el dispositivo del juego");
      return nullptr;
    }
    REXLOG_ERROR("AC6 presentación: no se pudo presentar en el dispositivo del juego; dispositivo propio");
  }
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

bool Ac6VkSwapchain::shared() const { return impl_->shared; }

bool Ac6VkSwapchain::Resize(uint32_t width, uint32_t height, DXGI_FORMAT format) {
  Impl& r = *impl_;
  std::unique_lock<std::mutex> shared_lock;
  if (r.shared) {
    shared_lock = std::unique_lock<std::mutex>(g_shared_mutex);
    if (g_shared_dead) return false;
  }
  r.Idle();
  r.ReleaseImages();
  r.width = width;
  r.height = height;
  r.dirty = true;
  for (Impl::Slot& s : r.slots)
    if (!(r.d3d ? r.CreateSlot(s, format) : r.CreateNativeSlot(s))) {
      REXLOG_ERROR("AC6 presentación Vulkan: no se pudo crear la imagen {}x{}", width, height);
      return false;
    }
  if (!r.d3d && !r.ClearNativeSlots()) {
    REXLOG_ERROR("AC6 presentación Vulkan: no se pudieron preparar los búferes");
    return false;
  }
  return true;
}

uint32_t Ac6VkSwapchain::BeginFrame(uint32_t max_latency) {
  Impl& r = *impl_;
  std::unique_lock<std::mutex> shared_lock;
  if (r.shared) {
    shared_lock = std::unique_lock<std::mutex>(g_shared_mutex);
    if (g_shared_dead) return r.index;
  }
  if (r.WaitForFences(r.device, 1, &r.slots[r.index].fence, VK_TRUE, 2000000000ull) != VK_SUCCESS) {
    REXLOG_ERROR("AC6 presentación Vulkan: la copia anterior no terminó");
    r.device_lost = true;
  }
  const bool fifo =
      r.mode == VK_PRESENT_MODE_FIFO_KHR || r.mode == VK_PRESENT_MODE_FIFO_RELAXED_KHR;
  if (fifo && r.WaitForPresentKHR && r.swapchain && !r.dirty && r.wait_timeouts < 3 &&
      r.ids.size() >= max_latency) {
    // Con VSync, que no se acumulen cuadros en la cola del monitor.
    const VkResult w = r.WaitForPresentKHR(r.device, r.swapchain, r.ids[r.ids.size() - max_latency],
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
                             bool allow_tearing, bool& lost, uint64_t vk_semaphore, uint64_t vk_value) {
  Impl& r = *impl_;
  std::unique_lock<std::mutex> shared_lock;
  if (r.shared) {
    shared_lock = std::unique_lock<std::mutex>(g_shared_mutex);
    if (g_shared_dead) {
      lost = false;
      return false;
    }
  }
  lost = r.device_lost;
  if (lost) return false;
  const VkPresentModeKHR wanted = r.Pick(sync, allow_tearing);
  if ((r.dirty || !r.swapchain || wanted != r.mode) && !r.CreateSwapchain(wanted)) return false;
  Impl::Slot& s = r.slots[r.index];
  uint32_t image = 0;
  // El swapchain lo usan también Reflex desde el hilo del juego (vkLatencySleepNV, marcadores): sincronización
  // externa con el mismo cerrojo.
  auto acquire = [&]() {
    std::lock_guard lock(g_reflex_mutex);
    return r.AcquireNextImageKHR(r.device, r.swapchain, 1000000000ull, s.acquired, VK_NULL_HANDLE, &image);
  };
  VkResult result = acquire();
  if (result == VK_ERROR_OUT_OF_DATE_KHR) {
    if (!r.CreateSwapchain(wanted)) return false;
    result = acquire();
  }
  if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR) {
    lost = r.device_lost = result == VK_ERROR_DEVICE_LOST || result == VK_ERROR_SURFACE_LOST_KHR;
    if (lost) REXLOG_ERROR("AC6 presentación Vulkan: se perdió la pantalla ({})", int(result));
    r.dirty = result == VK_ERROR_OUT_OF_DATE_KHR;
    return false;
  }
  if (result == VK_SUBOPTIMAL_KHR) r.dirty = true;

  namespace ar = rex::graphics::ac6reflex;
  const uint64_t id = std::max(r.present_id + 1, ar::present_id.load());
  const bool reflex = r.reflex_supported && (REXCVAR_GET(ac6_reflex) != "off" || REXCVAR_GET(ac6_reflex_log));
  if (r.reflex_supported) {
    std::lock_guard lock(g_reflex_mutex);
    r.UpdateReflex();
    if (reflex) r.Marker(id, VK_LATENCY_MARKER_RENDERSUBMIT_END_NV);
  }
  // E5: si el cuadro lo compuso Vulkan en este dispositivo, se espera a su barrera (sin pasar por la cola D3D12).
  const bool vulkan_painted = r.shared && vk_semaphore;
  const bool native = !r.d3d;  // E5: sin D3D12 (sin cuadro pintado: se copia el búfer tal cual)
  UINT64 value = vk_value;
  if (!vulkan_painted && !native) {
    value = ++r.fence_value;
    d3d_queue->Signal(r.fence.Get(), value);
  }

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
  b[0].srcQueueFamilyIndex = vulkan_painted || native ? VK_QUEUE_FAMILY_IGNORED : VK_QUEUE_FAMILY_EXTERNAL;
  b[0].dstQueueFamilyIndex = vulkan_painted || native ? VK_QUEUE_FAMILY_IGNORED : r.family;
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

  const VkSemaphore waits[2] = {s.acquired, vulkan_painted ? VkSemaphore(vk_semaphore) : r.d3d_done};
  const VkPipelineStageFlags stages[2] = {VK_PIPELINE_STAGE_TRANSFER_BIT,
                                          VK_PIPELINE_STAGE_TRANSFER_BIT};
  const uint64_t wait_values[2] = {0, value};
  const uint64_t signal_value = 0;
  VkD3D12FenceSubmitInfoKHR values{VK_STRUCTURE_TYPE_D3D12_FENCE_SUBMIT_INFO_KHR};
  values.waitSemaphoreValuesCount = 2;
  values.pWaitSemaphoreValues = wait_values;
  values.signalSemaphoreValuesCount = 1;
  values.pSignalSemaphoreValues = &signal_value;
  // E5: sin D3D12, el semáforo de la composición es de línea de tiempo propio.
  VkTimelineSemaphoreSubmitInfo timeline{VK_STRUCTURE_TYPE_TIMELINE_SEMAPHORE_SUBMIT_INFO};
  timeline.waitSemaphoreValueCount = vulkan_painted ? 2 : 1;
  timeline.pWaitSemaphoreValues = wait_values;
  timeline.signalSemaphoreValueCount = 1;
  timeline.pSignalSemaphoreValues = &signal_value;
  VkLatencySubmissionPresentIdNV submission{VK_STRUCTURE_TYPE_LATENCY_SUBMISSION_PRESENT_ID_NV};
  submission.presentID = id;
  if (reflex) values.pNext = timeline.pNext = &submission;
  VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO, native ? static_cast<const void*>(&timeline) : &values};
  submit.waitSemaphoreCount = native && !vulkan_painted ? 1 : 2;
  submit.pWaitSemaphores = waits;
  submit.pWaitDstStageMask = stages;
  submit.commandBufferCount = 1;
  submit.pCommandBuffers = &s.cmd;
  submit.signalSemaphoreCount = 1;
  submit.pSignalSemaphores = &r.rendered[image];
  r.ResetFences(r.device, 1, &s.fence);
  result = r.Submit(submit, s.fence);
  if (result != VK_SUCCESS) {
    REXLOG_ERROR("AC6 presentación Vulkan: fallo al enviar la copia ({})", int(result));
    lost = r.device_lost = true;
    return false;
  }
  r.index = (r.index + 1) % kBuffers;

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
  {
    std::lock_guard lock(g_reflex_mutex);
    if (reflex) r.Marker(id, VK_LATENCY_MARKER_PRESENT_START_NV);
    result = r.QueuePresent(present);
    if (reflex) r.Marker(id, VK_LATENCY_MARKER_PRESENT_END_NV);
  }
  const bool presented = result == VK_SUCCESS || result == VK_SUBOPTIMAL_KHR;
  if (presented) {
    r.present_id = id;
    if (r.ids.size() >= 64) r.ids.erase(r.ids.begin(), r.ids.begin() + 32);
    r.ids.push_back(id);
  }
  if (result != VK_SUCCESS) r.dirty = true;
  lost = r.device_lost = result == VK_ERROR_DEVICE_LOST || result == VK_ERROR_SURFACE_LOST_KHR;
  if (lost) REXLOG_ERROR("AC6 presentación Vulkan: se perdió la pantalla ({})", int(result));
  return presented;
}

}  // namespace rex::ui::d3d12
