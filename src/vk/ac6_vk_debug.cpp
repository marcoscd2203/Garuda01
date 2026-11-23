// AC6 Vulkan, paso 5: ver ac6_vk_debug.h. Código propio.

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "ac6_vk_debug.h"

#include <plume_vulkan.h>

#include "../../thirdparty/rexglue-sdk/thirdparty/renderdoc/renderdoc_app.h"

// La cabecera del SDK es la de la API 1.0.1; el puntero de dispositivo de una instancia Vulkan es
// su tabla de despacho (como RENDERDOC_DEVICEPOINTER_FROM_VKINSTANCE en las cabeceras nuevas).
#define AC6_RENDERDOC_DEVICE(inst) (*reinterpret_cast<void**>(inst))

#include <rex/cvar.h>
#include <rex/logging.h>

#include <fmt/format.h>

#include <atomic>
#include <cstdio>
#include <mutex>
#include <unordered_map>

REXCVAR_DEFINE_BOOL(ac6_vk_validation, false, "AC6/Vulkan",
                    "Capa de validación de Vulkan (con la de sincronización) en el dispositivo del "
                    "renderer propio; necesita el Vulkan SDK");
REXCVAR_DEFINE_BOOL(ac6_vk_renderdoc, false, "AC6/Vulkan",
                    "Carga RenderDoc (ac6_vk_renderdoc_dll) para capturar la reproducción");
REXCVAR_DEFINE_BOOL(ac6_vk_breadcrumbs, true, "AC6/Vulkan",
                    "Marcas de GPU (VK_AMD_buffer_marker) para saber dónde se pierde el dispositivo");
REXCVAR_DEFINE_STRING(ac6_vk_renderdoc_dll, "C:/Program Files/RenderDoc/renderdoc.dll",
                      "AC6/Vulkan", "Ruta de renderdoc.dll");

namespace ac6::vk::debug {
namespace {

constexpr uint32_t kMaxLoggedMessages = 40;

std::atomic<uint64_t> g_errors{0}, g_warnings{0};
std::mutex g_messages_mutex;
std::unordered_map<int32_t, uint64_t> g_messages;  // id del mensaje -> veces
RENDERDOC_API_1_0_1* g_renderdoc = nullptr;

VKAPI_ATTR VkBool32 VKAPI_CALL OnMessage(VkDebugUtilsMessageSeverityFlagBitsEXT severity,
                                         VkDebugUtilsMessageTypeFlagsEXT,
                                         const VkDebugUtilsMessengerCallbackDataEXT* data, void*) {
  const bool error = severity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
  (error ? g_errors : g_warnings).fetch_add(1, std::memory_order_relaxed);
  bool first = false;
  size_t distinct = 0;
  {
    std::lock_guard lock(g_messages_mutex);
    first = ++g_messages[data->messageIdNumber] == 1;
    distinct = g_messages.size();
  }
  if (first && distinct <= kMaxLoggedMessages) {
    // También a un archivo propio vaciado en cada mensaje: si la validación precede a un fallo,
    // el registro normal puede quedarse en el búfer.
    {
      std::lock_guard lock(g_messages_mutex);
      static FILE* file = std::fopen("ac6vk-validacion.txt", "w");
      if (file) {
        std::fprintf(file, "[%s] %s\n\n", error ? "error" : "aviso",
                     data->pMessage ? data->pMessage : "");
        std::fflush(file);
      }
    }
    if (error)
      REXLOG_ERROR("AC6 VK validación: {}", data->pMessage ? data->pMessage : "");
    else
      REXLOG_WARN("AC6 VK validación (aviso): {}", data->pMessage ? data->pMessage : "");
  }
  return VK_FALSE;
}

}  // namespace

void Configure() {
  plume::ac6ValidationEnabled = REXCVAR_GET(ac6_vk_validation);
  plume::ac6DebugCallback = &OnMessage;
  if (REXCVAR_GET(ac6_vk_renderdoc) && !g_renderdoc) {
    // RenderDoc debe estar cargado antes de crear la instancia de Vulkan.
    HMODULE module = GetModuleHandleW(L"renderdoc.dll");
    if (!module) {
      const std::string path = REXCVAR_GET(ac6_vk_renderdoc_dll);
      module = LoadLibraryA(path.c_str());
    }
    auto get_api = module ? reinterpret_cast<pRENDERDOC_GetAPI>(
                                GetProcAddress(module, "RENDERDOC_GetAPI"))
                          : nullptr;
    if (!get_api || !get_api(eRENDERDOC_API_Version_1_0_1, reinterpret_cast<void**>(&g_renderdoc)))
      g_renderdoc = nullptr;
    if (g_renderdoc)
      REXLOG_WARN("AC6 VK: RenderDoc cargado");
    else
      REXLOG_WARN("AC6 VK: no se pudo cargar RenderDoc ({}): instálalo o cambia ac6_vk_renderdoc_dll",
                  REXCVAR_GET(ac6_vk_renderdoc_dll));
  }
}

uint64_t Errors() { return g_errors.load(); }
uint64_t Warnings() { return g_warnings.load(); }

std::string Summary() {
  size_t distinct = 0;
  {
    std::lock_guard lock(g_messages_mutex);
    distinct = g_messages.size();
  }
  return fmt::format("validación {}: {} errores, {} avisos ({} mensajes distintos)",
                     plume::ac6ValidationEnabled ? "activa" : "apagada", Errors(), Warnings(),
                     distinct);
}

void BeginLabel(plume::RenderCommandList* list, const std::string& name, uint32_t color) {
  if (!list || !vkCmdBeginDebugUtilsLabelEXT) return;
  VkDebugUtilsLabelEXT label{VK_STRUCTURE_TYPE_DEBUG_UTILS_LABEL_EXT};
  label.pLabelName = name.c_str();
  label.color[0] = float((color >> 16) & 0xFF) / 255.0f;
  label.color[1] = float((color >> 8) & 0xFF) / 255.0f;
  label.color[2] = float(color & 0xFF) / 255.0f;
  label.color[3] = 1.0f;
  vkCmdBeginDebugUtilsLabelEXT(static_cast<plume::VulkanCommandList*>(list)->vk, &label);
}

void EndLabel(plume::RenderCommandList* list) {
  if (!list || !vkCmdEndDebugUtilsLabelEXT) return;
  vkCmdEndDebugUtilsLabelEXT(static_cast<plume::VulkanCommandList*>(list)->vk);
}

bool RenderDocLoaded() { return g_renderdoc != nullptr; }

bool StartCapture(plume::RenderInterface* iface, const std::string& path_template) {
  if (!g_renderdoc || !iface) return false;
  g_renderdoc->SetLogFilePathTemplate(path_template.c_str());
  auto* instance = static_cast<plume::VulkanInterface*>(iface)->instance;
  g_renderdoc->StartFrameCapture(AC6_RENDERDOC_DEVICE(instance), nullptr);
  return true;
}

bool EndCapture(plume::RenderInterface* iface) {
  if (!g_renderdoc || !iface) return false;
  auto* instance = static_cast<plume::VulkanInterface*>(iface)->instance;
  return g_renderdoc->EndFrameCapture(AC6_RENDERDOC_DEVICE(instance), nullptr) == 1;
}

// ---------------------------------------------------------------------------------------------
// Paso 6: marcas de GPU

namespace {
// Valor de una marca: cuadro (16 bits bajos) y operación + 1 (16 bits altos; 0 = ninguna).
uint32_t MarkerValue(uint64_t frame, uint32_t op) { return uint32_t(frame & 0xFFFF) | ((op + 1) << 16); }
}  // namespace

Breadcrumbs::Breadcrumbs() = default;
Breadcrumbs::~Breadcrumbs() { Shutdown(); }

bool Breadcrumbs::Init(plume::RenderDevice* device, uint32_t slots) {
  Shutdown();
  if (!REXCVAR_GET(ac6_vk_breadcrumbs) || !device || !vkCmdWriteBufferMarkerAMD) return false;
  if (!static_cast<plume::VulkanDevice*>(device)->ac6BufferMarker) return false;
  buffer_ = device->createBuffer(plume::RenderBufferDesc::ReadbackBuffer(sizeof(uint32_t) * 2 * slots));
  if (!buffer_) return false;
  buffer_->setName("AC6 marcas de GPU");
  data_ = static_cast<volatile uint32_t*>(buffer_->map());
  if (!data_) {
    buffer_.reset();
    return false;
  }
  for (uint32_t i = 0; i < 2 * slots; ++i) data_[i] = 0;
  slots_.assign(slots, Slot{});
  return true;
}

void Breadcrumbs::Shutdown() {
  if (buffer_ && data_) buffer_->unmap();
  data_ = nullptr;
  buffer_.reset();
  slots_.clear();
}

void Breadcrumbs::BeginSlot(uint32_t slot, uint64_t frame) {
  if (!enabled()) return;
  Slot& s = slots_[slot];
  s.frame = frame;
  s.ops.clear();
  s.open.clear();
}

void Breadcrumbs::Begin(plume::RenderCommandList* list, uint32_t slot, std::string what) {
  if (!enabled()) return;
  Slot& s = slots_[slot];
  const uint32_t op = uint32_t(s.ops.size());
  s.ops.push_back(std::move(what));
  s.open.push_back(op);
  vkCmdWriteBufferMarkerAMD(static_cast<plume::VulkanCommandList*>(list)->vk,
                            VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                            static_cast<plume::VulkanBuffer*>(buffer_.get())->vk,
                            sizeof(uint32_t) * (2 * slot), MarkerValue(s.frame, op));
}

void Breadcrumbs::End(plume::RenderCommandList* list, uint32_t slot) {
  if (!enabled()) return;
  Slot& s = slots_[slot];
  if (s.open.empty()) return;
  const uint32_t op = s.open.back();
  s.open.pop_back();
  vkCmdWriteBufferMarkerAMD(static_cast<plume::VulkanCommandList*>(list)->vk,
                            VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
                            static_cast<plume::VulkanBuffer*>(buffer_.get())->vk,
                            sizeof(uint32_t) * (2 * slot + 1), MarkerValue(s.frame, op));
}

std::string Breadcrumbs::Report() const {
  if (!enabled()) return "marcas de GPU no disponibles";
  std::string out = "marcas de GPU:";
  for (size_t i = 0; i < slots_.size(); ++i) {
    const Slot& s = slots_[i];
    auto describe = [&](uint32_t v) -> std::string {
      if (!v) return "ninguna";
      const uint32_t op = (v >> 16) - 1;
      const bool same_frame = (v & 0xFFFF) == (s.frame & 0xFFFF);
      return fmt::format("cuadro {} op {}{}", v & 0xFFFF, op,
                         same_frame && op < s.ops.size() ? " (" + s.ops[op] + ")" : std::string());
    };
    out += fmt::format(" | ranura {} (cuadro {}, {} ops): empezada {}, terminada {}", i,
                       s.frame & 0xFFFF, s.ops.size(), describe(data_[2 * i]),
                       describe(data_[2 * i + 1]));
  }
  return out;
}

int32_t DeviceError() { return plume::ac6DeviceError.load(); }

}  // namespace ac6::vk::debug
