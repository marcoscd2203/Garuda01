#include "ac6_vk_remaster.h"

#include "../ac6_texture_overrides.h"

namespace ac6::vk::remaster {

bool Active() { return textures::RemasterActive(); }

std::shared_ptr<const Image> Find(uint64_t content_hash, uint32_t width, uint32_t height, uint32_t mips,
                                  uint32_t guest_format) {
  const auto dds =
      textures::FindRemasterTexture(textures::BuildContentKey(content_hash, width, height, mips, guest_format));
  if (!dds || dds->is_cube || dds->depth_or_array_size != 1 || dds->mip_count != mips ||
      dds->subresources.size() != mips)
    return nullptr;
  const uint32_t scale = width ? dds->width / width : 0;
  if (scale < 1 || scale > 8 || dds->width != width * scale || dds->height != height * scale) return nullptr;
  auto image = std::make_shared<Image>();
  image->dxgi_format = uint32_t(dds->format);
  image->width = dds->width;
  image->height = dds->height;
  for (const auto& s : dds->subresources) image->mips.push_back({s.data.data(), s.data.size(), s.row_pitch});
  image->owner = dds;
  return image;
}

}  // namespace ac6::vk::remaster
