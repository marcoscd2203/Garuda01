// AC6Recomp, E4: DLSS (NGX con su API Vulkan) y XeSS (API Vulkan de libxess.dll) en la composición Vulkan. Las
// mismas entradas que FSR 3.1 (escena, profundidad, vectores y máscara de ac6_vk_compose.cpp) y el mismo plan
// (ac6_upscale_plan.cpp: calidad por proporción, jitter, banderas). Ambos piden extensiones (y XeSS además
// características) al crear la instancia y el dispositivo de plume: Prepare* se llama antes. Código propio.

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <plume_vulkan.h>

#include "ac6_vk_dlss_xess.h"

#include <rex/cvar.h>
#include <rex/logging.h>

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <future>
#include <mutex>
#include <string>
#include <vector>

#if defined(AC6_VK_DLSS)
#include <nvsdk_ngx_helpers_vk.h>
#include <nvsdk_ngx_vk.h>
#endif
#if defined(AC6_VK_XESS)
#include <xess/xess.h>
#include <xess/xess_vk.h>
#endif

REXCVAR_DECLARE(std::string, present_effect);
REXCVAR_DECLARE(double, ac6_upscale_jitter_scale);

namespace ac6::vk::upscalers {
namespace {

std::wstring ExeDir() {
  wchar_t path[MAX_PATH] = {};
  GetModuleFileNameW(nullptr, path, MAX_PATH);
  std::wstring dir(path);
  dir.resize(dir.find_last_of(L"\\/") + 1);
  return dir;
}

void AddUnique(std::vector<std::string>& list, const char* name) {
  if (name && std::find(list.begin(), list.end(), name) == list.end()) list.emplace_back(name);
}

#if defined(AC6_VK_XESS)
struct XessApi {
  bool tried = false, ok = false;
  decltype(&xessVKGetRequiredInstanceExtensions) instance_extensions = nullptr;
  decltype(&xessVKGetRequiredDeviceExtensions) device_extensions = nullptr;
  decltype(&xessVKGetRequiredDeviceFeatures) device_features = nullptr;
  decltype(&xessVKCreateContext) create = nullptr;
  decltype(&xessVKBuildPipelines) build = nullptr;
  decltype(&xessVKInit) init = nullptr;
  decltype(&xessVKExecute) execute = nullptr;
  decltype(&xessSetVelocityScale) velocity = nullptr;
  decltype(&xessGetPipelineBuildStatus) build_status = nullptr;
  decltype(&xessDestroyContext) destroy = nullptr;
};
XessApi g_xa;

bool LoadXess() {
  if (g_xa.tried) return g_xa.ok;
  g_xa.tried = true;
  const HMODULE dll = LoadLibraryExW((ExeDir() + L"libxess.dll").c_str(), nullptr,
                                     LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
  if (!dll) {
    REXLOG_ERROR("AC6 XeSS (Vulkan): no se encontró libxess.dll junto al juego");
    return false;
  }
#define AC6_XESS_FN(field, name) g_xa.field = reinterpret_cast<decltype(g_xa.field)>(GetProcAddress(dll, name))
  AC6_XESS_FN(instance_extensions, "xessVKGetRequiredInstanceExtensions");
  AC6_XESS_FN(device_extensions, "xessVKGetRequiredDeviceExtensions");
  AC6_XESS_FN(device_features, "xessVKGetRequiredDeviceFeatures");
  AC6_XESS_FN(create, "xessVKCreateContext");
  AC6_XESS_FN(build, "xessVKBuildPipelines");
  AC6_XESS_FN(init, "xessVKInit");
  AC6_XESS_FN(execute, "xessVKExecute");
  AC6_XESS_FN(velocity, "xessSetVelocityScale");
  AC6_XESS_FN(build_status, "xessGetPipelineBuildStatus");
  AC6_XESS_FN(destroy, "xessDestroyContext");
#undef AC6_XESS_FN
  g_xa.ok = g_xa.instance_extensions && g_xa.device_extensions && g_xa.device_features && g_xa.create && g_xa.init &&
            g_xa.execute && g_xa.velocity && g_xa.destroy;
  if (!g_xa.ok) REXLOG_ERROR("AC6 XeSS (Vulkan): libxess.dll no tiene la API Vulkan");
  return g_xa.ok;
}
#endif

// Copia propia de las estructuras de características que pide XeSS (su memoria es de la DLL).
std::vector<std::vector<uint8_t>> g_feature_copies;

size_t FeatureStructSize(VkStructureType type) {
  switch (type) {
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2: return sizeof(VkPhysicalDeviceFeatures2);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES: return sizeof(VkPhysicalDeviceVulkan11Features);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES: return sizeof(VkPhysicalDeviceVulkan12Features);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES: return sizeof(VkPhysicalDeviceVulkan13Features);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_FLOAT16_INT8_FEATURES:
      return sizeof(VkPhysicalDeviceShaderFloat16Int8Features);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_16BIT_STORAGE_FEATURES: return sizeof(VkPhysicalDevice16BitStorageFeatures);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_8BIT_STORAGE_FEATURES: return sizeof(VkPhysicalDevice8BitStorageFeatures);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_INTEGER_DOT_PRODUCT_FEATURES:
      return sizeof(VkPhysicalDeviceShaderIntegerDotProductFeatures);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SUBGROUP_SIZE_CONTROL_FEATURES:
      return sizeof(VkPhysicalDeviceSubgroupSizeControlFeatures);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_SUBGROUP_EXTENDED_TYPES_FEATURES:
      return sizeof(VkPhysicalDeviceShaderSubgroupExtendedTypesFeatures);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_FEATURES:
      return sizeof(VkPhysicalDeviceDescriptorIndexingFeatures);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SCALAR_BLOCK_LAYOUT_FEATURES:
      return sizeof(VkPhysicalDeviceScalarBlockLayoutFeatures);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_BUFFER_DEVICE_ADDRESS_FEATURES:
      return sizeof(VkPhysicalDeviceBufferDeviceAddressFeatures);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TIMELINE_SEMAPHORE_FEATURES:
      return sizeof(VkPhysicalDeviceTimelineSemaphoreFeatures);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SYNCHRONIZATION_2_FEATURES:
      return sizeof(VkPhysicalDeviceSynchronization2Features);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DYNAMIC_RENDERING_FEATURES:
      return sizeof(VkPhysicalDeviceDynamicRenderingFeatures);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MAINTENANCE_4_FEATURES: return sizeof(VkPhysicalDeviceMaintenance4Features);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MUTABLE_DESCRIPTOR_TYPE_FEATURES_EXT:
      return sizeof(VkPhysicalDeviceMutableDescriptorTypeFeaturesEXT);
    default: return 0;
  }
}

// Las de Vulkan 1.1/1.2 en bloque (VkPhysicalDeviceVulkan1xFeatures) chocan con las sueltas que ya pide plume
// (indexado de descriptores, scalar block layout, direcciones de búfer): se reparten en estructuras sueltas.
void SplitVulkan12(const VkPhysicalDeviceVulkan12Features& v, std::vector<VkBaseOutStructure*>& out) {
  auto add = [&](auto s) {
    g_feature_copies.emplace_back(sizeof(s));
    std::memcpy(g_feature_copies.back().data(), &s, sizeof(s));
    out.push_back(reinterpret_cast<VkBaseOutStructure*>(g_feature_copies.back().data()));
  };
  if (v.shaderFloat16 || v.shaderInt8) {
    VkPhysicalDeviceShaderFloat16Int8Features s{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_FLOAT16_INT8_FEATURES};
    s.shaderFloat16 = v.shaderFloat16;
    s.shaderInt8 = v.shaderInt8;
    add(s);
  }
  if (v.storageBuffer8BitAccess || v.uniformAndStorageBuffer8BitAccess || v.storagePushConstant8) {
    VkPhysicalDevice8BitStorageFeatures s{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_8BIT_STORAGE_FEATURES};
    s.storageBuffer8BitAccess = v.storageBuffer8BitAccess;
    s.uniformAndStorageBuffer8BitAccess = v.uniformAndStorageBuffer8BitAccess;
    s.storagePushConstant8 = v.storagePushConstant8;
    add(s);
  }
  if (v.shaderSubgroupExtendedTypes) {
    VkPhysicalDeviceShaderSubgroupExtendedTypesFeatures s{
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_SUBGROUP_EXTENDED_TYPES_FEATURES};
    s.shaderSubgroupExtendedTypes = VK_TRUE;
    add(s);
  }
  if (v.timelineSemaphore) {
    VkPhysicalDeviceTimelineSemaphoreFeatures s{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TIMELINE_SEMAPHORE_FEATURES};
    s.timelineSemaphore = VK_TRUE;
    add(s);
  }
  // Lo demás (indexado, scalar block layout, direcciones de búfer) ya lo pide plume si la tarjeta lo tiene.
}

void SplitVulkan11(const VkPhysicalDeviceVulkan11Features& v, std::vector<VkBaseOutStructure*>& out) {
  if (v.storageBuffer16BitAccess || v.uniformAndStorageBuffer16BitAccess || v.storagePushConstant16) {
    VkPhysicalDevice16BitStorageFeatures s{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_16BIT_STORAGE_FEATURES};
    s.storageBuffer16BitAccess = v.storageBuffer16BitAccess;
    s.uniformAndStorageBuffer16BitAccess = v.uniformAndStorageBuffer16BitAccess;
    s.storagePushConstant16 = v.storagePushConstant16;
    g_feature_copies.emplace_back(sizeof(s));
    std::memcpy(g_feature_copies.back().data(), &s, sizeof(s));
    out.push_back(reinterpret_cast<VkBaseOutStructure*>(g_feature_copies.back().data()));
  }
}

std::vector<VkBaseOutStructure*> g_extra_features;

// plume: añade a su cadena las características pedidas que no tenga ya.
void* MergeFeatures(void* plume_chain) {
  std::vector<VkStructureType> have;
  for (auto* s = static_cast<VkBaseOutStructure*>(plume_chain); s; s = s->pNext) have.push_back(s->sType);
  void* head = plume_chain;
  for (VkBaseOutStructure* s : g_extra_features) {
    if (std::find(have.begin(), have.end(), s->sType) != have.end()) {
      REXLOG_WARN("AC6 reescalado Vulkan: característica (sType {}) ya pedida por plume", int(s->sType));
      continue;
    }
    have.push_back(s->sType);
    s->pNext = static_cast<VkBaseOutStructure*>(head);
    head = s;
  }
  return head;
}

}  // namespace

void PrepareInstance() {
  const std::string effect = REXCVAR_GET(present_effect);
#if defined(AC6_VK_DLSS)
  if (effect == "dlss") {
    unsigned int instance_count = 0, device_count = 0;
    const char** instance_exts = nullptr;
    const char** device_exts = nullptr;
    if (NVSDK_NGX_SUCCEED(
            NVSDK_NGX_VULKAN_RequiredExtensions(&instance_count, &instance_exts, &device_count, &device_exts))) {
      for (unsigned int i = 0; i < instance_count; ++i) AddUnique(plume::ac6ExtraInstanceExtensions, instance_exts[i]);
      for (unsigned int i = 0; i < device_count; ++i) {
        // plume ya usa la versión KHR (núcleo de Vulkan 1.2); las dos juntas no son válidas.
        if (std::string(device_exts[i]) == "VK_EXT_buffer_device_address") continue;
        AddUnique(plume::ac6ExtraDeviceExtensions, device_exts[i]);
      }
      REXLOG_WARN("AC6 DLSS (Vulkan): {} extensiones de instancia y {} de dispositivo pedidas", instance_count,
                  device_count);
    }
  }
#endif
#if defined(AC6_VK_XESS)
  if (effect == "xess" && LoadXess()) {
    uint32_t count = 0, version = 0;
    const char* const* exts = nullptr;
    if (g_xa.instance_extensions(&count, &exts, &version) == XESS_RESULT_SUCCESS)
      for (uint32_t i = 0; i < count; ++i) AddUnique(plume::ac6ExtraInstanceExtensions, exts[i]);
    // XeSS pide Vulkan 1.3: la instancia se crea con esa versión si el cargador la tiene.
    const uint32_t loader = volkInitialize() == VK_SUCCESS ? volkGetInstanceVersion() : 0;  // plume lo repite
    if (version > plume::ac6InstanceApiVersion && loader >= version) plume::ac6InstanceApiVersion = version;
    REXLOG_WARN("AC6 XeSS (Vulkan): {} extensiones de instancia; Vulkan {}.{} mínimo (instancia {}.{})", count,
                VK_API_VERSION_MAJOR(version), VK_API_VERSION_MINOR(version),
                VK_API_VERSION_MAJOR(plume::ac6InstanceApiVersion), VK_API_VERSION_MINOR(plume::ac6InstanceApiVersion));
  }
#endif
}

void PrepareDevice(plume::RenderInterface* iface) {
  auto* vi = static_cast<plume::VulkanInterface*>(iface);
  if (!vi || !vi->instance) return;
  g_extra_features.clear();
  g_feature_copies.clear();
  g_feature_copies.reserve(64);  // las direcciones no deben moverse
  if (REXCVAR_GET(present_effect) == "fsr3") {
    // FSR 3.1.6 (SDK 2.4) usa derivadas en shaders de cómputo: extensión y característica, si la tarjeta las tiene.
    uint32_t count = 0;
    vkEnumeratePhysicalDevices(vi->instance, &count, nullptr);
    std::vector<VkPhysicalDevice> devices(count);
    vkEnumeratePhysicalDevices(vi->instance, &count, devices.data());
    for (VkPhysicalDevice pd : devices) {
      VkPhysicalDeviceComputeShaderDerivativesFeaturesKHR d{
          VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_COMPUTE_SHADER_DERIVATIVES_FEATURES_KHR};
      VkPhysicalDeviceFeatures2 f{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &d};
      vkGetPhysicalDeviceFeatures2(pd, &f);
      if (!d.computeDerivativeGroupLinear && !d.computeDerivativeGroupQuads) continue;
      AddUnique(plume::ac6ExtraDeviceExtensions, VK_KHR_COMPUTE_SHADER_DERIVATIVES_EXTENSION_NAME);
      d.pNext = nullptr;
      g_feature_copies.emplace_back(sizeof(d));
      std::memcpy(g_feature_copies.back().data(), &d, sizeof(d));
      g_extra_features.push_back(reinterpret_cast<VkBaseOutStructure*>(g_feature_copies.back().data()));
      REXLOG_WARN("AC6 FSR (Vulkan): derivadas en cómputo activadas (lineal {}, cuádruple {})",
                  bool(d.computeDerivativeGroupLinear), bool(d.computeDerivativeGroupQuads));
      break;
    }
  }
  {
    // E5: el swapchain va en este dispositivo; Reflex (VK_NV_low_latency2) necesita semáforos de línea de tiempo.
    uint32_t count = 0;
    vkEnumeratePhysicalDevices(vi->instance, &count, nullptr);
    std::vector<VkPhysicalDevice> devices(count);
    vkEnumeratePhysicalDevices(vi->instance, &count, devices.data());
    bool timeline = count > 0;
    for (VkPhysicalDevice pd : devices) {
      VkPhysicalDeviceTimelineSemaphoreFeatures t{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TIMELINE_SEMAPHORE_FEATURES};
      VkPhysicalDeviceFeatures2 f{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &t};
      vkGetPhysicalDeviceFeatures2(pd, &f);
      timeline = timeline && t.timelineSemaphore;
    }
    if (timeline) {
      AddUnique(plume::ac6ExtraDeviceExtensions, VK_NV_LOW_LATENCY_2_EXTENSION_NAME);
      VkPhysicalDeviceTimelineSemaphoreFeatures t{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TIMELINE_SEMAPHORE_FEATURES};
      t.timelineSemaphore = VK_TRUE;
      g_feature_copies.emplace_back(sizeof(t));
      std::memcpy(g_feature_copies.back().data(), &t, sizeof(t));
      g_extra_features.push_back(reinterpret_cast<VkBaseOutStructure*>(g_feature_copies.back().data()));
    }
  }
#if defined(AC6_VK_XESS)
  if (REXCVAR_GET(present_effect) == "xess" && LoadXess()) {
    uint32_t count = 0;
    vkEnumeratePhysicalDevices(vi->instance, &count, nullptr);
    std::vector<VkPhysicalDevice> devices(count);
    vkEnumeratePhysicalDevices(vi->instance, &count, devices.data());
    bool xess_features = false;
    for (VkPhysicalDevice pd : devices) {
      VkPhysicalDeviceProperties props{};
      vkGetPhysicalDeviceProperties(pd, &props);
      if (props.deviceType != VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU && count > 1) continue;
      uint32_t n = 0;
      const char* const* exts = nullptr;
      if (g_xa.device_extensions(vi->instance, pd, &n, &exts) == XESS_RESULT_SUCCESS)
        for (uint32_t i = 0; i < n; ++i) AddUnique(plume::ac6ExtraDeviceExtensions, exts[i]);
      void* features = nullptr;
      if (g_xa.device_features(vi->instance, pd, &features) == XESS_RESULT_SUCCESS && features && !xess_features) {
        xess_features = true;
        std::string types;
        for (auto* s = static_cast<VkBaseOutStructure*>(features); s; s = s->pNext) {
          types += std::to_string(int(s->sType)) + " ";
          if (s->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES) {
            SplitVulkan12(*reinterpret_cast<VkPhysicalDeviceVulkan12Features*>(s), g_extra_features);
          } else if (s->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES) {
            SplitVulkan11(*reinterpret_cast<VkPhysicalDeviceVulkan11Features*>(s), g_extra_features);
          } else if (s->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2) {
            // Las básicas: plume ya activa todas las que tiene la tarjeta.
          } else if (const size_t size = FeatureStructSize(s->sType)) {
            g_feature_copies.emplace_back(size);
            std::memcpy(g_feature_copies.back().data(), s, size);
            g_extra_features.push_back(reinterpret_cast<VkBaseOutStructure*>(g_feature_copies.back().data()));
          } else {
            REXLOG_WARN("AC6 XeSS (Vulkan): característica desconocida (sType {}), no se pide", int(s->sType));
          }
        }
        REXLOG_WARN("AC6 XeSS (Vulkan): {} extensiones de dispositivo; características pedidas (sType): {}", n, types);
      }
    }
  }
#endif
  plume::ac6MergeDeviceFeatures = g_extra_features.empty() ? nullptr : &MergeFeatures;
}

// ---------------------------------------------------------------------------------------------------------------
// Reescalado.

namespace {

#if defined(AC6_VK_DLSS)
struct Dlss {
  bool tried = false, ready = false;
  std::atomic<bool> failed{false};  // NGX no está o no admite DLSS (se lee desde el hilo del CP)
  std::future<bool> init;           // iniciar NGX tarda varios segundos: en segundo plano
  NVSDK_NGX_Parameter* params = nullptr;
  NVSDK_NGX_Handle* handle = nullptr;
  uint32_t rw = 0, rh = 0, ow = 0, oh = 0;
  VkDevice device = VK_NULL_HANDLE;
};
Dlss g_dlss;

NVSDK_NGX_PerfQuality_Value DlssQuality(double ratio) {
  return ratio < 1.05   ? NVSDK_NGX_PerfQuality_Value_DLAA
         : ratio < 1.6  ? NVSDK_NGX_PerfQuality_Value_MaxQuality
         : ratio < 1.85 ? NVSDK_NGX_PerfQuality_Value_Balanced
         : ratio < 2.5  ? NVSDK_NGX_PerfQuality_Value_MaxPerf
                        : NVSDK_NGX_PerfQuality_Value_UltraPerformance;
}

bool InitDlssWork(plume::VulkanDevice* dev) {
  const auto start = std::chrono::steady_clock::now();
  const std::wstring data = ExeDir() + L"cache";
  std::error_code ec;
  std::filesystem::create_directories(data, ec);
  NVSDK_NGX_Result r = NVSDK_NGX_VULKAN_Init_with_ProjectID(
      "6f1d3b0e-7c52-4b8e-9a64-0ac6f1e5d201", NVSDK_NGX_ENGINE_TYPE_CUSTOM, "1.0", data.c_str(),
      dev->renderInterface->instance, dev->physicalDevice, dev->vk, vkGetInstanceProcAddr, vkGetDeviceProcAddr);
  if (NVSDK_NGX_FAILED(r)) {
    REXLOG_ERROR("AC6 DLSS (Vulkan): NGX no disponible (0x{:08X})", uint32_t(r));
    return false;
  }
  g_dlss.device = dev->vk;
  r = NVSDK_NGX_VULKAN_GetCapabilityParameters(&g_dlss.params);
  int available = 0;
  if (NVSDK_NGX_FAILED(r) ||
      NVSDK_NGX_FAILED(g_dlss.params->Get(NVSDK_NGX_Parameter_SuperSampling_Available, &available)) || !available) {
    REXLOG_ERROR("AC6 DLSS (Vulkan): esta tarjeta o controlador no lo admite (0x{:08X})", uint32_t(r));
    return false;
  }
  REXLOG_WARN("AC6 DLSS (Vulkan): NGX listo en {:.0f} ms (en segundo plano)",
              std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
  return true;
}

// kReady: NGX listo. kPending: iniciándose en segundo plano.
Status InitDlss(plume::VulkanDevice* dev) {
  if (!g_dlss.tried) {
    g_dlss.tried = true;
    g_dlss.init = std::async(std::launch::async, InitDlssWork, dev);
  }
  if (g_dlss.init.valid()) {
    if (g_dlss.init.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return Status::kPending;
    g_dlss.ready = g_dlss.init.get();
    if (!g_dlss.ready) g_dlss.failed = true;
  }
  return g_dlss.ready ? Status::kReady : Status::kFailed;
}

NVSDK_NGX_Resource_VK Res(const Image& i, bool write) {
  return NVSDK_NGX_Create_ImageView_Resource_VK(reinterpret_cast<VkImageView>(i.view), reinterpret_cast<VkImage>(i.image),
                                                {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}, VkFormat(i.format), i.width,
                                                i.height, write);
}
#endif

#if defined(AC6_VK_XESS)
struct Xess {
  bool tried = false, ready = false;
  xess_context_handle_t context = nullptr;
  uint32_t rw = 0, rh = 0, ow = 0, oh = 0;
  bool initialized = false;
};
Xess g_xess;

xess_vk_image_view_info View(const Image& i) {
  xess_vk_image_view_info v{};
  v.imageView = reinterpret_cast<VkImageView>(i.view);
  v.image = reinterpret_cast<VkImage>(i.image);
  v.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
  v.format = VkFormat(i.format);
  v.width = i.width;
  v.height = i.height;
  return v;
}
#endif

}  // namespace

bool Available(uint32_t mode) {
  switch (mode) {
#if defined(AC6_VK_DLSS)
    case kDlss: return !g_dlss.failed.load();
#endif
#if defined(AC6_VK_XESS)
    case kXess: return !(g_xess.tried && !g_xess.ready) && !(g_xa.tried && !g_xa.ok);
#endif
    default: return false;
  }
}

Status Prepare(uint32_t mode, plume::RenderDevice* device, VkHandle cb_handle, uint32_t rw, uint32_t rh, uint32_t ow,
               uint32_t oh, bool& reset) {
  auto* dev = static_cast<plume::VulkanDevice*>(device);
  VkCommandBuffer cb = reinterpret_cast<VkCommandBuffer>(cb_handle);
#if defined(AC6_VK_DLSS)
  if (mode == kDlss) {
    if (const Status init = InitDlss(dev); init != Status::kReady) return init;
    if (g_dlss.handle && g_dlss.rw == rw && g_dlss.rh == rh && g_dlss.ow == ow && g_dlss.oh == oh) return Status::kReady;
    if (g_dlss.handle) {
      vkDeviceWaitIdle(dev->vk);
      NVSDK_NGX_VULKAN_ReleaseFeature(g_dlss.handle);
      g_dlss.handle = nullptr;
    }
    NVSDK_NGX_DLSS_Create_Params c{};
    c.Feature.InWidth = rw;
    c.Feature.InHeight = rh;
    c.Feature.InTargetWidth = ow;
    c.Feature.InTargetHeight = oh;
    c.Feature.InPerfQualityValue = DlssQuality(double(oh) / rh);
    c.InFeatureCreateFlags = NVSDK_NGX_DLSS_Feature_Flags_MVLowRes | NVSDK_NGX_DLSS_Feature_Flags_DepthInverted;
    const NVSDK_NGX_Result r = NGX_VULKAN_CREATE_DLSS_EXT1(dev->vk, cb, 1, 1, &g_dlss.handle, g_dlss.params, &c);
    if (NVSDK_NGX_FAILED(r)) {
      g_dlss.handle = nullptr;
      g_dlss.ready = false;
      g_dlss.failed = true;
      REXLOG_ERROR("AC6 DLSS (Vulkan): no se pudo crear {}x{} -> {}x{} (0x{:08X})", rw, rh, ow, oh, uint32_t(r));
      return Status::kFailed;
    }
    REXLOG_ERROR("AC6 reescalado activo (Vulkan): DLSS {}x{} -> {}x{}", rw, rh, ow, oh);
    g_dlss.rw = rw, g_dlss.rh = rh, g_dlss.ow = ow, g_dlss.oh = oh;
    reset = true;
    return Status::kReady;
  }
#endif
#if defined(AC6_VK_XESS)
  if (mode == kXess) {
    if (!g_xess.tried) {
      g_xess.tried = true;
      if (!LoadXess()) return Status::kFailed;
      const xess_result_t r =
          g_xa.create(dev->renderInterface->instance, dev->physicalDevice, dev->vk, &g_xess.context);
      if (r < XESS_RESULT_SUCCESS) {
        REXLOG_ERROR("AC6 XeSS (Vulkan): esta tarjeta o controlador no lo admite ({})", int(r));
        return Status::kFailed;
      }
      g_xess.ready = true;
      // Los pipelines se compilan en segundo plano (mientras, el cuadro va con reescalado bilineal).
      if (g_xa.build)
        g_xa.build(g_xess.context, VK_NULL_HANDLE, false,
                   XESS_INIT_FLAG_INVERTED_DEPTH | XESS_INIT_FLAG_LDR_INPUT_COLOR | XESS_INIT_FLAG_RESPONSIVE_PIXEL_MASK);
    }
    if (!g_xess.ready) return Status::kFailed;
    // Ya listo con este tamaño: no se vuelve a preguntar por los pipelines (los avisos del SDK, positivos, dejaban la
    // composición en «pendiente» y sin generación de cuadros).
    if (g_xess.initialized && g_xess.rw == rw && g_xess.rh == rh && g_xess.ow == ow && g_xess.oh == oh)
      return Status::kReady;
    if (g_xa.build_status && g_xa.build_status(g_xess.context) < XESS_RESULT_SUCCESS) return Status::kPending;
    if (g_xess.initialized) vkDeviceWaitIdle(dev->vk);
    xess_vk_init_params_t p{};
    p.outputResolution = {ow, oh};
    const double ratio = double(oh) / rh;
    p.qualitySetting = ratio < 1.05   ? XESS_QUALITY_SETTING_AA
                       : ratio < 1.4  ? XESS_QUALITY_SETTING_ULTRA_QUALITY
                       : ratio < 1.6  ? XESS_QUALITY_SETTING_QUALITY
                       : ratio < 1.85 ? XESS_QUALITY_SETTING_BALANCED
                       : ratio < 2.5  ? XESS_QUALITY_SETTING_PERFORMANCE
                                      : XESS_QUALITY_SETTING_ULTRA_PERFORMANCE;
    p.initFlags = XESS_INIT_FLAG_INVERTED_DEPTH | XESS_INIT_FLAG_LDR_INPUT_COLOR | XESS_INIT_FLAG_RESPONSIVE_PIXEL_MASK;
    const xess_result_t r = g_xa.init(g_xess.context, &p);
    if (r < XESS_RESULT_SUCCESS) {
      g_xess.ready = false;
      REXLOG_ERROR("AC6 XeSS (Vulkan): no se pudo crear {}x{} -> {}x{} ({})", rw, rh, ow, oh, int(r));
      return Status::kFailed;
    }
    g_xa.velocity(g_xess.context, float(rw), float(rh));
    REXLOG_ERROR("AC6 reescalado activo (Vulkan): XeSS {}x{} -> {}x{}", rw, rh, ow, oh);
    g_xess.initialized = true;
    g_xess.rw = rw, g_xess.rh = rh, g_xess.ow = ow, g_xess.oh = oh;
    reset = true;
    return Status::kReady;
  }
#endif
  (void)dev, (void)cb, (void)rw, (void)rh, (void)ow, (void)oh, (void)reset;
  return Status::kFailed;
}

bool Dispatch(uint32_t mode, VkHandle cb_handle, const Inputs& in) {
  VkCommandBuffer cb = reinterpret_cast<VkCommandBuffer>(cb_handle);
  const float js = float(REXCVAR_GET(ac6_upscale_jitter_scale));
#if defined(AC6_VK_DLSS)
  if (mode == kDlss && g_dlss.handle) {
    NVSDK_NGX_Resource_VK color = Res(in.color, false), output = Res(in.output, true), depth = Res(in.depth, false),
                          mv = Res(in.motion, false), mask = Res(in.mask, false);
    NVSDK_NGX_VK_DLSS_Eval_Params e{};
    e.Feature.pInColor = &color;
    e.Feature.pInOutput = &output;
    e.pInDepth = &depth;
    e.pInMotionVectors = &mv;
    e.pInBiasCurrentColorMask = &mask;
    e.InJitterOffsetX = -in.jx * js;
    e.InJitterOffsetY = -in.jy * js;
    e.InRenderSubrectDimensions = {in.color.width, in.color.height};
    e.InReset = in.reset ? 1 : 0;
    e.InMVScaleX = float(in.color.width);
    e.InMVScaleY = float(in.color.height);
    e.InFrameTimeDeltaInMsec = in.dt;
    const NVSDK_NGX_Result r = NGX_VULKAN_EVALUATE_DLSS_EXT(cb, g_dlss.handle, g_dlss.params, &e);
    if (NVSDK_NGX_FAILED(r)) {
      g_dlss.ready = false;
      g_dlss.failed = true;
      REXLOG_ERROR("AC6 DLSS (Vulkan): fallo al reescalar (0x{:08X})", uint32_t(r));
      return false;
    }
    return true;
  }
#endif
#if defined(AC6_VK_XESS)
  if (mode == kXess && g_xess.initialized) {
    xess_vk_execute_params_t e{};
    e.colorTexture = View(in.color);
    e.velocityTexture = View(in.motion);
    e.depthTexture = View(in.depth);
    e.responsivePixelMaskTexture = View(in.mask);
    e.outputTexture = View(in.output);
    e.jitterOffsetX = -in.jx * js;
    e.jitterOffsetY = -in.jy * js;
    e.exposureScale = 1.0f;
    e.resetHistory = in.reset ? 1 : 0;
    e.inputWidth = in.color.width;
    e.inputHeight = in.color.height;
    const xess_result_t r = g_xa.execute(g_xess.context, cb, &e);
    if (r < XESS_RESULT_SUCCESS) {
      g_xess.ready = false;
      REXLOG_ERROR("AC6 XeSS (Vulkan): fallo al reescalar ({})", int(r));
      return false;
    }
    return true;
  }
#endif
  (void)cb, (void)in, (void)js;
  return false;
}

void Shutdown() {
#if defined(AC6_VK_DLSS)
  if (g_dlss.init.valid()) g_dlss.ready = g_dlss.init.get();
  if (g_dlss.handle) NVSDK_NGX_VULKAN_ReleaseFeature(g_dlss.handle);
  if (g_dlss.params) NVSDK_NGX_VULKAN_DestroyParameters(g_dlss.params);
  if (g_dlss.ready || g_dlss.params) NVSDK_NGX_VULKAN_Shutdown1(g_dlss.device);
  g_dlss.handle = nullptr;
  g_dlss.params = nullptr;
  g_dlss.ready = false;
#endif
#if defined(AC6_VK_XESS)
  if (g_xess.context) g_xa.destroy(g_xess.context);
  g_xess = Xess{};
#endif
}

}  // namespace ac6::vk::upscalers
