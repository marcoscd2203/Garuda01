// AC6Recomp: ver ac6_vk_swapchain.h. Código propio.

#include <native/ui/ac6_vk_swapchain.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <mutex>
#include <thread>
#include <string>
#include <vector>
#include <rex/cvar.h>

REXCVAR_DECLARE(bool, ac6_hdr);
#include <rex/graphics/ac6_reflex.h>
#include <rex/graphics/ac6_vblank.h>
#include <algorithm>
#include <bit>
#include <cstring>
#include <utility>
#include <vector>

#include <rex/logging.h>
#include <native/ui/ac6_vk_compose.h>

#ifndef VK_NO_PROTOTYPES
#define VK_NO_PROTOTYPES
#endif
#ifndef VK_USE_PLATFORM_WIN32_KHR
#define VK_USE_PLATFORM_WIN32_KHR
#endif
#include <vulkan/vulkan.h>

namespace rex::ui {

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
  X(CreateImage)                       \
  X(DestroyImage)                      \
  X(GetImageMemoryRequirements)        \
  X(AllocateMemory)                    \
  X(FreeMemory)                        \
  X(BindImageMemory)                   \
  X(CreateSwapchainKHR)                \
  X(DestroySwapchainKHR)               \
  X(GetSwapchainImagesKHR)             \
  X(AcquireNextImageKHR)               \
  X(QueuePresentKHR)

REXCVAR_DEFINE_BOOL(ac6_reflex_log, false, "UI/Vulkan", "AC6Recomp (pruebas): registra la latencia de Reflex");
REXCVAR_DEFINE_STRING(ac6_reflex, "off", "UI/Vulkan",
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

  VkInstance instance = VK_NULL_HANDLE;
  VkPhysicalDevice physical = VK_NULL_HANDLE;
  VkDevice device = VK_NULL_HANDLE;
  VkQueue queue = VK_NULL_HANDLE;
  uint32_t family = 0;
  VkSurfaceKHR surface = VK_NULL_HANDLE;
  VkCommandPool pool = VK_NULL_HANDLE;
  // En el dispositivo de plume: no es dueño de la instancia, el dispositivo ni la cola.
  bool shared = false;
  std::mutex* queue_mutex = nullptr;

  struct Slot {
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    // HDR10 (ac6_hdr): la composición convierte aquí la imagen a PQ y se presenta esta.
    VkImage hdr_image = VK_NULL_HANDLE;
    VkDeviceMemory hdr_memory = VK_NULL_HANDLE;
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

  bool InitShared(HWND hwnd);
  bool InitCommon(HWND hwnd, bool present_wait, bool reflex);
  void Idle();
  VkResult Submit(const VkSubmitInfo& submit, VkFence fence);
  VkResult QueuePresent(const VkPresentInfoKHR& present);
  void ReleaseImages();
  void ReleaseSwapchain();
  bool CreateNativeSlot(Slot& s);
  bool MakeImage(VkFormat format, VkImageUsageFlags usage, VkImage& image, VkDeviceMemory& memory);
  bool hdr_wanted = false;  // ac6_hdr al arrancar
  bool hdr_on = false;      // el swapchain actual es HDR10 (ST.2084)
  bool ClearNativeSlots();
  VkPresentModeKHR Pick(const std::string& sync, bool tearing);
  bool CreateSwapchain(VkPresentModeKHR wanted);
  void Destroy();
  void Marker(uint64_t id, VkLatencyMarkerNV marker);
  void UpdateReflex();
  void BeginReflexFrame(uint64_t frame);
};

namespace {
// --- Refresco del monitor (ac6_vblank.h) ---------------------------------------------------------------------------
int64_t SteadyNs() {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// Hilo que espera cada refresco de la pantalla de la ventana (D3DKMTWaitForVerticalBlankEvent: sin gasto de CPU) y
// publica su hora y su periodo, filtrados (el hilo se despierta con unas décimas de retraso variable).
class VblankClock {
 public:
  void Watch(HWND hwnd) {
    hwnd_.store(hwnd);
    reopen_.store(true);
    if (!thread_.joinable()) thread_ = std::jthread([this](std::stop_token stop) { Run(stop); });
  }

 private:
  struct OpenAdapter {
    HDC dc;
    UINT adapter;
    LUID luid;
    UINT source;
  };
  struct WaitVblank {
    UINT adapter, device, source;
  };
  struct CloseAdapter {
    UINT adapter;
  };

  void Run(std::stop_token stop) {
    namespace vb = rex::graphics::vblank;
    const HMODULE gdi = LoadLibraryW(L"gdi32.dll");
    if (!gdi) return;
    const auto open = reinterpret_cast<LONG(WINAPI*)(OpenAdapter*)>(GetProcAddress(gdi, "D3DKMTOpenAdapterFromHdc"));
    const auto wait = reinterpret_cast<LONG(WINAPI*)(const WaitVblank*)>(GetProcAddress(gdi, "D3DKMTWaitForVerticalBlankEvent"));
    const auto close = reinterpret_cast<LONG(WINAPI*)(const CloseAdapter*)>(GetProcAddress(gdi, "D3DKMTCloseAdapter"));
    if (!open || !wait || !close) return;
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
    WaitVblank w{};
    bool opened = false;
    double last = 0, period = 0;
    int64_t first = 0;
    int count = 0;
    while (!stop.stop_requested()) {
      if (reopen_.exchange(false) || !opened) {
        if (opened) {
          const CloseAdapter c{w.adapter};
          close(&c);
          opened = false;
        }
        vb::period_ns.store(0);
        count = 0;
        MONITORINFOEXW info{};
        info.cbSize = sizeof(info);
        if (GetMonitorInfoW(MonitorFromWindow(hwnd_.load(), MONITOR_DEFAULTTOPRIMARY), &info)) {
          OpenAdapter o{};
          o.dc = CreateDCW(info.szDevice, nullptr, nullptr, nullptr);
          if (o.dc) {
            opened = open(&o) == 0;
            DeleteDC(o.dc);
            w = {o.adapter, 0, o.source};
          }
        }
        if (!opened) {
          std::this_thread::sleep_for(std::chrono::seconds(1));
          continue;
        }
      }
      if (wait(&w) != 0) {  // pantalla apagada o adaptador perdido
        vb::period_ns.store(0);
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
        reopen_.store(true);
        continue;
      }
      const int64_t now = SteadyNs();
      if (count == 0) first = now;
      ++count;
      if (count <= 60) {  // primera medida: la media de un segundo
        if (count == 60) {
          period = double(now - first) / 59.0;
          last = double(now);
          if (period < 2.0e6 || period > 60.0e6) count = 0;
        }
        continue;
      }
      const double steps = std::max(1.0, std::round((double(now) - last) / period));
      const double expected = last + steps * period, error = double(now) - expected;
      if (steps > 30.0 || std::fabs(error) > 0.3 * period) {  // cambió el modo de la pantalla o hubo una pausa
        vb::period_ns.store(0);
        count = 0;
        continue;
      }
      const double limited = std::clamp(error, -3.0e5, 3.0e5);
      last = expected + 0.05 * limited;
      period += 0.0005 * limited / steps;
      vb::last_ns.store(int64_t(last), std::memory_order_relaxed);
      vb::period_ns.store(int64_t(period), std::memory_order_relaxed);
    }
    if (opened) {
      const CloseAdapter c{w.adapter};
      close(&c);
    }
  }

  std::atomic<HWND> hwnd_{nullptr};
  std::atomic<bool> reopen_{false};
  std::jthread thread_;
};
VblankClock g_vblank_clock;

// Después de presentar un cuadro nuevo del juego: su fase respecto del refresco y los refrescos repetidos o saltados.
void NotePresentPhase(bool synced) {
  namespace vb = rex::graphics::vblank;
  static int64_t s_last_index = INT64_MIN;
  vb::synced.store(synced, std::memory_order_relaxed);
  const int64_t period = vb::period_ns.load(std::memory_order_relaxed), last = vb::last_ns.load(std::memory_order_relaxed);
  if (!synced || period <= 0) {
    s_last_index = INT64_MIN;
    return;
  }
  const double at = double(SteadyNs() - last) / double(period);
  const double phase = at - std::floor(at);
  double error = phase - vb::kTargetPhase;
  error -= std::round(error);
  vb::phase_error_ns.store(int64_t(error * double(period)), std::memory_order_relaxed);
  vb::phase_samples.fetch_add(1, std::memory_order_release);
  // Índice del refresco en que se verá, contado desde una referencia fija que avanza con el reloj del monitor.
  static double s_ref = 0;
  static int64_t s_ref_index = 0;
  if (s_last_index == INT64_MIN) s_ref = double(last), s_ref_index = 0;
  const int64_t steps = std::llround((double(last) - s_ref) / double(period));
  s_ref_index += steps;
  s_ref = double(last);
  const int64_t index = s_ref_index + int64_t(std::floor(at));
  if (s_last_index != INT64_MIN) {
    const int64_t gap = index - s_last_index;
    if (gap <= 0) vb::skipped.fetch_add(1, std::memory_order_relaxed);
    else if (gap > 1) vb::repeated.fetch_add(uint32_t(std::min<int64_t>(gap - 1, 1000)), std::memory_order_relaxed);
  }
  s_last_index = index;
}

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
  std::string wanted = REXCVAR_GET(ac6_reflex);
  // Boost automático: solo mientras la GPU va al límite (ac6reflex::gpu_bound); si no, como «on».
  if (wanted == "boost" && !rex::graphics::ac6reflex::gpu_bound.load(std::memory_order_relaxed)) wanted = "on";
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

// El dispositivo, la instancia y una cola de plume (ac6::vk::compose::GetPresentVulkan).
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

  VkSemaphoreCreateInfo semaphore{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};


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
    if (s.hdr_image) DestroyImage(device, s.hdr_image, nullptr);
    if (s.hdr_memory) FreeMemory(device, s.hdr_memory, nullptr);
    s.image = s.hdr_image = VK_NULL_HANDLE;
    s.memory = s.hdr_memory = VK_NULL_HANDLE;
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
  if (surface && DestroySurfaceKHR) DestroySurfaceKHR(instance, surface, nullptr);
  if (!shared) {
    if (device && DestroyDevice) DestroyDevice(device, nullptr);
    if (instance && DestroyInstance) DestroyInstance(instance, nullptr);
  }
  device = VK_NULL_HANDLE;
  pool = VK_NULL_HANDLE;
  surface = VK_NULL_HANDLE;
  sleep_semaphore = VK_NULL_HANDLE;
}

// Búfer propio en memoria de la tarjeta; la composición pinta en él y aquí se copia al swapchain.
bool Ac6VkSwapchain::Impl::MakeImage(VkFormat format, VkImageUsageFlags usage, VkImage& image,
                                     VkDeviceMemory& memory) {
  VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
  info.imageType = VK_IMAGE_TYPE_2D;
  info.format = format;
  info.extent = {width, height, 1};
  info.mipLevels = 1;
  info.arrayLayers = 1;
  info.samples = VK_SAMPLE_COUNT_1_BIT;
  info.usage = usage;
  if (CreateImage(device, &info, nullptr, &image) != VK_SUCCESS) return false;
  VkMemoryRequirements req;
  GetImageMemoryRequirements(device, image, &req);
  VkPhysicalDeviceMemoryProperties mp{};
  GetPhysicalDeviceMemoryProperties(physical, &mp);
  uint32_t type = UINT32_MAX;
  for (uint32_t i = 0; i < mp.memoryTypeCount && type == UINT32_MAX; ++i)
    if ((req.memoryTypeBits & (1u << i)) &&
        (mp.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT))
      type = i;
  if (type == UINT32_MAX) return false;
  VkMemoryDedicatedAllocateInfo dedicated{VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO};
  dedicated.image = image;
  VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, &dedicated};
  alloc.allocationSize = req.size;
  alloc.memoryTypeIndex = type;
  return AllocateMemory(device, &alloc, nullptr, &memory) == VK_SUCCESS &&
         BindImageMemory(device, image, memory, 0) == VK_SUCCESS;
}

// Búfer propio en memoria de la tarjeta; la composición pinta en él y aquí se copia al swapchain. Con HDR, además
// la imagen de 10 bits a la que la composición la convierte (y el búfer SDR se lee como textura).
bool Ac6VkSwapchain::Impl::CreateNativeSlot(Slot& s) {
  const VkImageUsageFlags usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
                                  VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT |
                                  (hdr_wanted ? VK_IMAGE_USAGE_SAMPLED_BIT : 0);
  if (!MakeImage(VK_FORMAT_B8G8R8A8_UNORM, usage, s.image, s.memory)) return false;
  return !hdr_wanted ||
         MakeImage(VK_FORMAT_A2B10G10R10_UNORM_PACK32,
                   VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
                   s.hdr_image, s.hdr_memory);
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
  std::vector<VkImage> clear_images;
  for (Slot& s : slots) {
    clear_images.push_back(s.image);
    if (s.hdr_image) clear_images.push_back(s.hdr_image);
  }
  for (VkImage image : clear_images) {
    VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.subresourceRange = range;
    b.image = image;
    b.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    b.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    b.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    CmdPipelineBarrier(first.cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr,
                       0, nullptr, 1, &b);
    const VkClearColorValue black{{0.0f, 0.0f, 0.0f, 1.0f}};
    CmdClearColorImage(first.cmd, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &black, 1, &range);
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
  // HDR10: 10 bits con PQ (ST.2084) y primarios BT.2020; si la pantalla no lo ofrece, SDR.
  if (hdr_wanted)
    for (VkFormat f : {VK_FORMAT_A2B10G10R10_UNORM_PACK32, VK_FORMAT_A2R10G10B10_UNORM_PACK32})
      for (const auto& have : formats)
        if (!pick && have.format == f && have.colorSpace == VK_COLOR_SPACE_HDR10_ST2084_EXT) pick = &have;
  const bool hdr = pick != nullptr;
  if (hdr_wanted && hdr != hdr_on || (hdr_wanted && !swapchain))
    REXLOG_WARN("AC6 presentación Vulkan: HDR10 {}", hdr ? "activo (ST.2084, BT.2020)" : "no disponible en esta pantalla; SDR");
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
  hdr_on = hdr;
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
uint64_t Ac6VkSwapchain::vk_buffer(uint32_t i) const { return uint64_t(impl_->slots[i].image); }
uint64_t Ac6VkSwapchain::vk_hdr_buffer(uint32_t i) const {
  return impl_->hdr_on ? uint64_t(impl_->slots[i].hdr_image) : 0;
}

std::unique_ptr<Ac6VkSwapchain> Ac6VkSwapchain::Create(HWND hwnd) {
  auto impl = std::make_unique<Impl>();
  impl->hdr_wanted = REXCVAR_GET(ac6_hdr);
  const bool ok = impl->InitShared(hwnd);
  std::unique_ptr<Ac6VkSwapchain> out(new Ac6VkSwapchain(std::move(impl)));
  if (!ok) {
    REXLOG_ERROR("AC6 presentación: no se pudo crear el swapchain en el dispositivo del juego");
    return nullptr;
  }
  std::lock_guard lock(g_shared_mutex);
  if (g_shared_dead) return nullptr;
  g_shared = out->impl_.get();
  g_vblank_clock.Watch(hwnd);
  ac6::vk::compose::SetBeforeDeviceDestroyed(&ReleaseSharedBeforeDevice);
  REXLOG_ERROR("AC6 presentación: swapchain en el dispositivo Vulkan del juego");
  return out;
}

bool Ac6VkSwapchain::shared() const { return impl_->shared; }

bool Ac6VkSwapchain::Resize(uint32_t width, uint32_t height) {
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
    if (!r.CreateNativeSlot(s)) {
      REXLOG_ERROR("AC6 presentación Vulkan: no se pudo crear la imagen {}x{}", width, height);
      return false;
    }
  if (!r.ClearNativeSlots()) {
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

bool Ac6VkSwapchain::Present(const std::string& sync,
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
  // Si la composición pintó el cuadro, se espera a su barrera; si no, se copia el búfer tal cual.
  const bool vulkan_painted = vk_semaphore != 0;
  const uint64_t value = vk_value;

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
  const VkImage source = r.hdr_on && s.hdr_image ? s.hdr_image : s.image;
  b[0].image = source;
  b[0].oldLayout = VK_IMAGE_LAYOUT_GENERAL;
  b[0].newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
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
  r.CmdBlitImage(s.cmd, source, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, r.images[image],
                 VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit,
                 same ? VK_FILTER_NEAREST : VK_FILTER_LINEAR);
  b[0].oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
  b[0].newLayout = VK_IMAGE_LAYOUT_GENERAL;
  b[0].srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
  b[0].dstAccessMask = 0;
  b[1].oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
  b[1].newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
  b[1].srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
  b[1].dstAccessMask = 0;
  r.CmdPipelineBarrier(s.cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0,
                       0, nullptr, 0, nullptr, 2, b);
  r.EndCommandBuffer(s.cmd);

  const VkSemaphore waits[2] = {s.acquired, VkSemaphore(vk_semaphore)};
  const VkPipelineStageFlags stages[2] = {VK_PIPELINE_STAGE_TRANSFER_BIT,
                                          VK_PIPELINE_STAGE_TRANSFER_BIT};
  const uint64_t wait_values[2] = {0, value};
  const uint64_t signal_value = 0;
  // El semáforo de la composición es de línea de tiempo.
  VkTimelineSemaphoreSubmitInfo timeline{VK_STRUCTURE_TYPE_TIMELINE_SEMAPHORE_SUBMIT_INFO};
  timeline.waitSemaphoreValueCount = vulkan_painted ? 2 : 1;
  timeline.pWaitSemaphoreValues = wait_values;
  timeline.signalSemaphoreValueCount = 1;
  timeline.pSignalSemaphoreValues = &signal_value;
  VkLatencySubmissionPresentIdNV submission{VK_STRUCTURE_TYPE_LATENCY_SUBMISSION_PRESENT_ID_NV};
  submission.presentID = id;
  if (reflex) timeline.pNext = &submission;
  VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO, &timeline};
  submit.waitSemaphoreCount = vulkan_painted ? 2 : 1;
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
    // Solo los cuadros nuevos del juego: los repintados de la interfaz conservan el número.
    static uint64_t s_frame = 0;
    const uint64_t frame = ar::present_id.load();
    if (frame != s_frame) {
      s_frame = frame;
      NotePresentPhase(r.mode != VK_PRESENT_MODE_IMMEDIATE_KHR);
    }
    r.present_id = id;
    if (r.ids.size() >= 64) r.ids.erase(r.ids.begin(), r.ids.begin() + 32);
    r.ids.push_back(id);
  }
  if (result != VK_SUCCESS) r.dirty = true;
  lost = r.device_lost = result == VK_ERROR_DEVICE_LOST || result == VK_ERROR_SURFACE_LOST_KHR;
  if (lost) REXLOG_ERROR("AC6 presentación Vulkan: se perdió la pantalla ({})", int(result));
  return presented;
}

}  // namespace rex::ui
