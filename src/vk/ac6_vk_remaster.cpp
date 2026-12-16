#include "ac6_vk_remaster.h"

#include "../ac6_texture_overrides.h"

#include <xxhash.h>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif
#include <rex/graphics/pipeline/texture/cache.h>
#include <rex/logging.h>

namespace ac6::vk::remaster {

bool Active() { return textures::RemasterActive(); }

namespace {
std::mutex g_dynamic_mutex;
std::vector<std::pair<uint64_t, std::shared_ptr<const Image>>> g_dynamic;  // las más recientes al final
}  // namespace

void SetDynamic(uint64_t content_hash, std::shared_ptr<const Image> image) {
  std::lock_guard lock(g_dynamic_mutex);
  std::erase_if(g_dynamic, [&](const auto& e) { return e.first == content_hash; });
  g_dynamic.emplace_back(content_hash, std::move(image));
  if (g_dynamic.size() > 32) g_dynamic.erase(g_dynamic.begin());
}

std::shared_ptr<const Image> FindDynamic(uint64_t content_hash) {
  std::lock_guard lock(g_dynamic_mutex);
  for (const auto& e : g_dynamic)
    if (e.first == content_hash) return e.second;
  return nullptr;
}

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

// AC6Recomp (15/12/2026): el volcado escribía cuatro archivos por textura nueva en el hilo de grabación (tirones al
// activarlo). Ahora la copia va a una cola y un hilo de baja prioridad la escribe; con más de 256 MB pendientes se
// descarta lo nuevo (se volverá a pedir la próxima vez que se cargue esa textura en otra sesión).
namespace {
struct DumpJob {
  std::string key;
  textures::DdsImageData dds;
  textures::TextureDumpMetadata meta;
  size_t bytes = 0;
};
std::mutex g_dump_mutex;
std::condition_variable g_dump_cv;
std::deque<DumpJob> g_dump_queue;
size_t g_dump_bytes = 0;
constexpr size_t kDumpMaxBytes = size_t(256) << 20;

void DumpWorker() {
#if defined(_WIN32)
  SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
#endif
  for (;;) {
    DumpJob job;
    {
      std::unique_lock lock(g_dump_mutex);
      g_dump_cv.wait(lock, [] { return !g_dump_queue.empty(); });
      job = std::move(g_dump_queue.front());
      g_dump_queue.pop_front();
      g_dump_bytes -= job.bytes;
    }
    std::string error;
    if (textures::DumpExists(job.key)) {
      textures::MirrorDumpToCurrentSession(job.key, &error);
      continue;
    }
    if (!textures::WriteDdsToFile(textures::GetTextureDumpDdsPath(job.key), job.dds, &error) ||
        !textures::WriteDumpMetadata(textures::GetTextureDumpMetadataPath(job.key), job.meta, &error) ||
        !textures::WriteDdsToFile(textures::GetTextureDumpCurrentSessionDdsPath(job.key), job.dds, &error) ||
        !textures::WriteDumpMetadata(textures::GetTextureDumpCurrentSessionMetadataPath(job.key), job.meta, &error))
      REXLOG_WARN("AC6 VK mods: no se pudo volcar {} ({})", job.key, error);
  }
}
}  // namespace

void QueueDump(std::string key, textures::DdsImageData dds, textures::TextureDumpMetadata meta) {
  static std::once_flag s_once;
  std::call_once(s_once, [] { std::thread(DumpWorker).detach(); });
  size_t bytes = 0;
  for (const auto& sub : dds.subresources) bytes += sub.data.size();
  std::lock_guard lock(g_dump_mutex);
  if (g_dump_bytes + bytes > kDumpMaxBytes) {
    static int s_dropped = 0;
    if (++s_dropped <= 8) REXLOG_WARN("AC6 VK volcado: cola llena, {} queda para otra vez", key);
    g_dumped.erase(key);
    return;
  }
  g_dump_bytes += bytes;
  g_dump_queue.push_back({std::move(key), std::move(dds), std::move(meta), bytes});
  g_dump_cv.notify_one();
}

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
  QueueDump(std::move(key), std::move(dds), std::move(meta));
}

}  // namespace ac6::vk::remaster
