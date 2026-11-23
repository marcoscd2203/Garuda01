#pragma once
// AC6 Vulkan, paso 5 (PENDIENTES.md): validación, nombres y etiquetas de depuración y RenderDoc
// para el dispositivo plume del renderer propio. Código propio.

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace plume {
struct RenderBuffer;
struct RenderCommandList;
struct RenderDevice;
struct RenderInterface;
}  // namespace plume

namespace ac6::vk::debug {

// Antes de crear la interfaz de plume: activa la validación (ac6_vk_validation) y carga RenderDoc
// (ac6_vk_renderdoc) si se piden.
void Configure();

// Mensajes de validación vistos (errores y avisos) y texto de resumen.
uint64_t Errors();
uint64_t Warnings();
std::string Summary();

// Etiquetas de depuración (VK_EXT_debug_utils) en una lista de órdenes; no hacen nada sin la extensión.
void BeginLabel(plume::RenderCommandList* list, const std::string& name, uint32_t color = 0);
void EndLabel(plume::RenderCommandList* list);

// Captura de RenderDoc de lo que se envía entre las dos llamadas (solo si RenderDoc está cargado).
bool RenderDocLoaded();
bool StartCapture(plume::RenderInterface* iface, const std::string& path_template);
bool EndCapture(plume::RenderInterface* iface);

// Paso 6: marcas de GPU (VK_AMD_buffer_marker). Cada operación escribe una marca al empezar y otra
// al terminar; si se pierde el dispositivo, Report() dice en qué operación de qué cuadro estaba.
class Breadcrumbs {
 public:
  Breadcrumbs();
  ~Breadcrumbs();
  bool Init(plume::RenderDevice* device, uint32_t slots);  // false sin la extensión o con ac6_vk_breadcrumbs apagado
  void Shutdown();
  bool enabled() const { return data_ != nullptr; }
  void BeginSlot(uint32_t slot, uint64_t frame);
  void Begin(plume::RenderCommandList* list, uint32_t slot, std::string what);
  void End(plume::RenderCommandList* list, uint32_t slot);
  std::string Report() const;

 private:
  struct Slot {
    uint64_t frame = 0;
    std::vector<std::string> ops;
    std::vector<uint32_t> open;  // operaciones empezadas y aún sin cerrar (anidadas)
  };
  std::unique_ptr<plume::RenderBuffer> buffer_;
  volatile uint32_t* data_ = nullptr;
  std::vector<Slot> slots_;
};

// Error de envío o espera de plume (VK_ERROR_DEVICE_LOST...), 0 si ninguno.
int32_t DeviceError();

}  // namespace ac6::vk::debug
