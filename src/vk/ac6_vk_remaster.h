#pragma once
// AC6 Vulkan: texturas remasterizadas (mismo paquete y claves que el motor D3D12).
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace ac6::vk::remaster {

struct Mip {
  const uint8_t* data;
  size_t size;
  uint32_t row_pitch;
};
struct Image {
  uint32_t dxgi_format, width, height;
  std::vector<Mip> mips;
  std::shared_ptr<const void> owner;
};

bool Active();
// Imagen para el contenido (huella de la base y de los mips, como en el motor D3D12), o vacío.
std::shared_ptr<const Image> Find(uint64_t content_hash, uint32_t width, uint32_t height, uint32_t mips,
                                  uint32_t guest_format);

}  // namespace ac6::vk::remaster
