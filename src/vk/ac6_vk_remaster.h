#pragma once
// AC6 Vulkan: texturas remasterizadas.
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include <rex/graphics/xenos.h>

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
// Imagen para el contenido (huella de la base y de los mips), o vacío.
// pending: aún en el disco; se pidió al hilo de carga y hay que volver a mirar más tarde.
std::shared_ptr<const Image> Find(uint64_t content_hash, uint32_t width, uint32_t height, uint32_t mips,
                                  uint32_t guest_format, bool* pending = nullptr);

// Imágenes HD hechas en tiempo de ejecución (la silueta del HUD de los aviones del mod): la huella es la del contenido
// del invitado que sustituyen. Se guardan las últimas; cualquier hilo.
void SetDynamic(uint64_t content_hash, std::shared_ptr<const Image> image);
std::shared_ptr<const Image> FindDynamic(uint64_t content_hash);
// Mods de texturas (ac6_texture_swaps_*): claves, carpetas y archivos DDS de siempre.
// Aquí el reemplazo puede ser además un múltiplo entero del tamaño original.
bool ReplaceActive();
bool DumpActive();
std::shared_ptr<const Image> FindReplacement(const rex::graphics::xenos::xe_gpu_texture_fetch_t& fetch, bool is_signed,
                                             uint32_t dxgi_format, uint32_t width, uint32_t height, uint32_t levels,
                                             uint64_t content_hash);
// `content_hash`: la huella de Find; niveles sin huecos entre filas.
void Dump(const rex::graphics::xenos::xe_gpu_texture_fetch_t& fetch, bool is_signed, uint32_t dxgi_format,
          uint32_t width, uint32_t height, uint64_t content_hash, const std::vector<Mip>& mips, uint64_t frame);

}  // namespace ac6::vk::remaster
