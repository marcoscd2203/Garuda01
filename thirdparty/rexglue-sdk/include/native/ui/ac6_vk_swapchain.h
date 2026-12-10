#pragma once
// AC6Recomp: entrega a pantalla por Vulkan, en el dispositivo de plume del renderer propio. La composición pinta
// en los búferes de este swapchain y aquí se copian a la ventana. Código propio.

#include <cstdint>
#include <memory>
#include <string>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace rex::ui {

class Ac6VkSwapchain {
 public:
  static constexpr uint32_t kBuffers = 3;

  // nullptr: no se pudo crear el swapchain en el dispositivo del juego.
  static std::unique_ptr<Ac6VkSwapchain> Create(HWND hwnd);
  ~Ac6VkSwapchain();

  // Crea los búferes (en negro y en GENERAL); el swapchain, al presentar.
  bool Resize(uint32_t width, uint32_t height);
  // VkImage B8G8R8A8 del búfer i (en GENERAL entre cuadros).
  uint64_t vk_buffer(uint32_t i) const;
  // Imagen HDR10 (A2B10G10R10, PQ) del búfer i si el swapchain es HDR; 0 si no.
  uint64_t vk_hdr_buffer(uint32_t i) const;
  // Búfer en el que pintar; espera a que Vulkan haya terminado de copiarlo y limita los cuadros en cola.
  uint32_t BeginFrame(uint32_t max_latency);
  // Presenta el búfer actual. lost: se perdió el dispositivo. vk_semaphore/vk_value: barrera de la composición
  // (0: no se pintó nada y se copia el búfer tal cual).
  bool Present(const std::string& sync, bool allow_tearing, bool& lost, uint64_t vk_semaphore = 0,
               uint64_t vk_value = 0);
  bool shared() const;

 public:
  struct Impl;

 private:
  explicit Ac6VkSwapchain(std::unique_ptr<Impl> impl);
  std::unique_ptr<Impl> impl_;
};

}  // namespace rex::ui
