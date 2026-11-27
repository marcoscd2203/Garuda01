#pragma once
// AC6Recomp, E4: DLSS y XeSS con sus API Vulkan, para la composición Vulkan (ac6_vk_compose.cpp). Código propio.


#include <cstdint>

namespace plume {
struct RenderInterface;
struct RenderDevice;
}  // namespace plume

namespace ac6::vk::upscalers {

// Objetos Vulkan sin incluir vulkan.h aquí (volk y windows.h van en un orden concreto): VkImage, VkImageView,
// VkCommandBuffer y VkFormat como enteros.
using VkHandle = uint64_t;

// Modos (los de ac6::vk::compose::TemporalMode).
constexpr uint32_t kDlss = 2, kXess = 3;

// Antes de crear la instancia de plume / antes de crear su dispositivo: extensiones (y características) que piden
// NGX y XeSS. Solo si present_effect elige uno de ellos (con los demás, el dispositivo no cambia).
void PrepareInstance();
void PrepareDevice(plume::RenderInterface* iface);

// El modo funciona en esta PC (o aún no se sabe).
bool Available(uint32_t mode);

enum class Status { kReady, kPending, kFailed };
// Prepara el reescalador para estos tamaños (DLSS graba su creación en `cb`). `reset`: se acaba de crear.
Status Prepare(uint32_t mode, plume::RenderDevice* device, VkHandle cb, uint32_t rw, uint32_t rh, uint32_t ow,
               uint32_t oh, bool& reset);

struct Image {
  VkHandle image = 0;
  VkHandle view = 0;
  uint32_t format = 0;  // VkFormat
  uint32_t width = 0, height = 0;
};
// Entradas en SHADER_READ_ONLY_OPTIMAL y salida en GENERAL.
struct Inputs {
  Image color, depth, motion, mask, output;
  float jx = 0.0f, jy = 0.0f, dt = 16.67f;
  bool reset = false;
};
bool Dispatch(uint32_t mode, VkHandle cb, const Inputs& in);

void Shutdown();

}  // namespace ac6::vk::upscalers
