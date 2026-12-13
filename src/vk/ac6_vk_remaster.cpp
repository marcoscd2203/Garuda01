#include "ac6_vk_remaster.h"

#include "../ac6_texture_overrides.h"

#include <xxhash.h>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <rex/graphics/pipeline/texture/cache.h>
#include <rex/logging.h>

namespace ac6::vk::remaster {

bool Active() { return textures::RemasterActive(); }

std::shared_ptr<const Image> Find(uint64_t content_hash, uint32_t width, uint32_t height, uint32_t mips,
                                  uint32_t guest_format, bool* pending) {
  const auto dds =
      textures::FindRemasterTexture(textures::BuildContentKey(content_hash, width, height, mips, guest_format), pending);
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

namespace {
struct KeyAccess : rex::graphics::TextureCache {
  using rex::graphics::TextureCache::BindingInfoFromFetchConstant;
  using rex::graphics::TextureCache::TextureKey;
};

bool StableKey(const rex::graphics::xenos::xe_gpu_texture_fetch_t& fetch, bool is_signed, uint64_t& hash,
               std::string& text, textures::TextureDumpMetadata* meta = nullptr) {
  KeyAccess::TextureKey k;
  KeyAccess::BindingInfoFromFetchConstant(fetch, k, nullptr);
  if (!k.base_page && !k.mip_page) return false;
  k.signed_separate = is_signed ? 1 : 0;
  hash = XXH3_64bits(&k, sizeof(k));
  text = textures::BuildTextureStableKey(hash, k.base_page, k.mip_page, uint32_t(k.dimension), k.GetWidth(),
                                         k.GetHeight(), k.GetDepthOrArraySize(), k.mip_max_level + 1,
                                         uint32_t(k.format), uint32_t(k.endianness), k.tiled != 0,
                                         k.packed_mips != 0, k.signed_separate != 0, false);
  if (meta) {
    meta->base_page = k.base_page;
    meta->mip_page = k.mip_page;
    meta->dimension = uint32_t(k.dimension);
    meta->mip_count = k.mip_max_level + 1;
    meta->guest_format = uint32_t(k.format);
    meta->endianness = uint32_t(k.endianness);
    meta->tiled = k.tiled != 0;
    meta->packed_mips = k.packed_mips != 0;
    meta->signed_separate = k.signed_separate != 0;
  }
  return true;
}

std::unordered_set<std::string> g_warned, g_dumped;
std::unordered_map<std::string, std::shared_ptr<const Image>> g_replacements;  // solo el hilo de grabación
}  // namespace

bool ReplaceActive() { return textures::TextureReplacementSourcesPresent(); }
bool DumpActive() { return textures::TextureDumpEnabled(); }

std::shared_ptr<const Image> FindReplacement(const rex::graphics::xenos::xe_gpu_texture_fetch_t& fetch, bool is_signed,
                                             uint32_t dxgi_format, uint32_t width, uint32_t height, uint32_t levels,
                                             uint64_t content_hash) {
  uint64_t hash;
  std::string key;
  if (!dxgi_format || !StableKey(fetch, is_signed, hash, key)) return nullptr;
  auto path = textures::ResolveReplacementDdsPath(key);
  if (!path) {  // clave de contenido: la de los volcados, válida aunque cambie la dirección
    key = textures::BuildContentKey(content_hash, width, height, uint32_t(fetch.mip_max_level) + 1, uint32_t(fetch.format));
    path = textures::ResolveReplacementDdsPath(key);
  }
  if (!path) return nullptr;
  const std::string cache_key = key + path->string();
  if (const auto it = g_replacements.find(cache_key); it != g_replacements.end()) return it->second;
  auto& out = g_replacements[cache_key];
  auto dds = std::make_shared<textures::DdsImageData>();
  std::string error;
  if (!textures::LoadDdsFromFile(*path, *dds, &error)) {
    if (g_warned.insert(key).second) REXLOG_WARN("AC6 VK mods: {}: {}", path->string(), error);
    return nullptr;
  }
  if (dds->is_cube || uint32_t(dds->format) != dxgi_format || dds->depth_or_array_size != 1 || !dds->width ||
      dds->width % width || dds->height % height || dds->width / width != dds->height / height ||
      dds->mip_count != levels || dds->subresources.size() != levels) {
    if (g_warned.insert(key).second)
      REXLOG_WARN("AC6 VK mods: {} no cuadra: {} {}x{} y {} niveles; se espera {} {}x{} (o un múltiplo) y {}",
                  path->string(), textures::DescribeDxgiFormat(dds->format), dds->width, dds->height, dds->mip_count,
                  textures::DescribeDxgiFormat(DXGI_FORMAT(dxgi_format)), width, height, levels);
    return nullptr;
  }
  auto image = std::make_shared<Image>();
  image->dxgi_format = dxgi_format;
  image->width = dds->width;
  image->height = dds->height;
  for (const auto& sub : dds->subresources) image->mips.push_back({sub.data.data(), sub.data.size(), sub.row_pitch});
  image->owner = dds;
  REXLOG_INFO("AC6 VK mods: {} sustituida por {}", key, path->string());
  out = image;
  return out;
}

void Dump(const rex::graphics::xenos::xe_gpu_texture_fetch_t& fetch, bool is_signed, uint32_t dxgi_format,
          uint32_t width, uint32_t height, uint64_t content_hash, const std::vector<Mip>& mips, uint64_t frame) {
  const auto format = DXGI_FORMAT(dxgi_format);
  static int s_skipped = 0;
  if (!dxgi_format || !textures::IsSupportedTextureSwapFormat(format)) {
    if (++s_skipped <= 8) REXLOG_WARN("AC6 VK volcado: formato DXGI {} sin soportar ({}x{})", dxgi_format, width, height);
    return;
  }
  textures::TextureDumpMetadata meta;
  std::string key;
  if (!StableKey(fetch, is_signed, meta.texture_key_hash, key, &meta)) {
    if (++s_skipped <= 8) REXLOG_WARN("AC6 VK volcado: sin clave estable ({}x{})", width, height);
    return;
  }
  key = textures::BuildContentKey(content_hash, width, height, meta.mip_count, meta.guest_format);
  if (!g_dumped.insert(key).second) return;
  std::string error;
  if (textures::DumpExists(key)) {
    textures::MirrorDumpToCurrentSession(key, &error);
    return;
  }
  textures::DdsImageData dds;
  dds.format = format;
  dds.dimension = ::ac6::textures::DdsDimension::kTexture2D;
  dds.width = width;
  dds.height = height;
  dds.mip_count = uint32_t(mips.size());
  for (uint32_t l = 0; l < mips.size(); ++l) {
    textures::DdsSubresource sub;
    sub.width = std::max(width >> l, 1u);
    sub.height = std::max(height >> l, 1u);
    sub.row_pitch = mips[l].row_pitch;
    sub.slice_pitch = uint32_t(mips[l].size);
    sub.data.assign(mips[l].data, mips[l].data + mips[l].size);
    dds.subresources.push_back(std::move(sub));
  }
  meta.stable_key = key;
  meta.width = width;
  meta.height = height;
  meta.dxgi_format = dxgi_format;
  meta.frame_index = frame;
  if (!textures::WriteDdsToFile(textures::GetTextureDumpDdsPath(key), dds, &error) ||
      !textures::WriteDumpMetadata(textures::GetTextureDumpMetadataPath(key), meta, &error) ||
      !textures::WriteDdsToFile(textures::GetTextureDumpCurrentSessionDdsPath(key), dds, &error) ||
      !textures::WriteDumpMetadata(textures::GetTextureDumpCurrentSessionMetadataPath(key), meta, &error))
    REXLOG_WARN("AC6 VK mods: no se pudo volcar {} ({})", key, error);
}

}  // namespace ac6::vk::remaster
