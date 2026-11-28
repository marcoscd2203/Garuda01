#pragma once
// AC6Recomp: entrega a pantalla por Vulkan. El presentador sigue componiendo en D3D12 (reescalado y
// menús) sobre texturas compartidas; un dispositivo Vulkan propio, en la misma tarjeta, las copia a
// su swapchain. Código propio.

#include <cstdint>
#include <memory>
#include <string>

#include <native/ui/d3d12/d3d12_provider.h>

namespace rex::ui::d3d12 {

class Ac6VkSwapchain {
 public:
  static constexpr uint32_t kBuffers = 3;

  // nullptr: no hay Vulkan en esta tarjeta o no se pudo compartir (se usa DXGI).
  // E5: device nulo = sin D3D12 (solo en el dispositivo de plume; búferes Vulkan propios, vk_buffer).
  static std::unique_ptr<Ac6VkSwapchain> Create(ID3D12Device* device, HWND hwnd);
  ~Ac6VkSwapchain();

  // Crea las texturas en las que dibuja D3D12 (estado inicial PRESENT); el swapchain, al presentar.
  bool Resize(uint32_t width, uint32_t height, DXGI_FORMAT format);
  ID3D12Resource* buffer(uint32_t i) const;
  // E5 (sin D3D12): VkImage B8G8R8A8 del búfer i (en GENERAL entre cuadros).
  uint64_t vk_buffer(uint32_t i) const;
  // Búfer en el que pintar; espera a que Vulkan haya terminado de copiarlo y limita los cuadros en cola.
  uint32_t BeginFrame(uint32_t max_latency);
  // Presenta el búfer actual, tras lo ya enviado a la cola. lost: se perdió el dispositivo.
  // E5: vk_semaphore/vk_value (barrera de la composición Vulkan, mismo dispositivo): el cuadro ya está pintado
  // por Vulkan y no se espera a la cola D3D12.
  bool Present(ID3D12CommandQueue* queue, const std::string& sync, bool allow_tearing, bool& lost,
               uint64_t vk_semaphore = 0, uint64_t vk_value = 0);
  // E5: el swapchain va en el dispositivo Vulkan del juego.
  bool shared() const;

 public:
  struct Impl;

 private:
  explicit Ac6VkSwapchain(std::unique_ptr<Impl> impl);
  std::unique_ptr<Impl> impl_;
};

}  // namespace rex::ui::d3d12
