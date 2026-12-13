#include "ac6_vk_glyphs.h"

#include "../ac6_texture_overrides.h"

#include <array>
#include <atomic>
#include <cstdio>
#include <filesystem>
#include <map>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>

#include <rex/cvar.h>
#include <rex/input/sdl/pad_family.h>
#include <rex/logging.h>

#if defined(_WIN32)
#include <windows.h>
#endif

REXCVAR_DEFINE_STRING(ac6_pad_glyphs, "auto", "AC6/Input",
                      "Button icons: auto (follow the controller in use), xbox360 (original), xboxseries, "
                      "playstation, switch");

namespace ac6::vk::glyphs {
namespace {

// Estilos con carpeta propia; el 0 es el original del juego.
enum Style : int { kOriginal = 0, kXboxSeries = 1, kPlayStation = 2, kSwitch = 3, kStyleCount = 4 };
constexpr std::array<const char*, kStyleCount> kStyleDir = {"", "xboxseries", "playstation", "switch"};

Style StyleFromName(const std::string& name) {
  if (name == "xboxseries" || name == "xbox") return kXboxSeries;
  if (name == "playstation" || name == "ps") return kPlayStation;
  if (name == "switch" || name == "nintendo") return kSwitch;
  return kOriginal;  // «xbox360» y cualquier otro valor
}

Style CurrentStyle() {
  const std::string name = REXCVAR_GET(ac6_pad_glyphs);
  if (name != "auto" && !name.empty()) return StyleFromName(name);
  switch (rex::input::sdl::ActivePadFamily()) {
    case rex::input::sdl::PadFamily::kXboxOne:
      return kXboxSeries;
    case rex::input::sdl::PadFamily::kPlayStation:
      return kPlayStation;
    case rex::input::sdl::PadFamily::kNintendo:
      return kSwitch;
    default:
      return kOriginal;  // sin mando, mando de Xbox 360 o solo teclado
  }
}

std::filesystem::path ExeDir() {
#if defined(_WIN32)
  wchar_t buffer[MAX_PATH * 2] = {};
  const DWORD len = GetModuleFileNameW(nullptr, buffer, static_cast<DWORD>(std::size(buffer)));
  if (len > 0 && len < std::size(buffer)) return std::filesystem::path(buffer).parent_path();
#endif
  std::error_code ec;
  return std::filesystem::current_path(ec);
}

struct Index {
  // Por estilo: huella de contenido -> archivo (el nombre lleva la clave entera, que se comprueba al usarlo).
  std::array<std::unordered_map<uint64_t, std::filesystem::path>, kStyleCount> files;
  std::unordered_set<uint64_t> all;
};

const Index& GetIndex() {
  static const Index index = [] {
    Index out;
    const std::filesystem::path root = ExeDir() / "glifos";
    std::error_code ec;
    for (int s = 1; s < kStyleCount; ++s) {
      const std::filesystem::path dir = root / kStyleDir[s];
      if (!std::filesystem::is_directory(dir, ec)) continue;
      for (const auto& e : std::filesystem::directory_iterator(dir, ec)) {
        const std::string name = e.path().filename().string();
        unsigned long long hash = 0;
        if (e.path().extension() != ".dds" || name.size() < 18 || name[0] != 'c' ||
            std::sscanf(name.c_str() + 1, "%16llx", &hash) != 1)
          continue;
        out.files[s][hash] = e.path();
        out.all.insert(hash);
      }
    }
    size_t n = 0;
    for (const auto& f : out.files) n += f.size();
    REXLOG_INFO("AC6 glifos: {} iconos propios para {} texturas del juego", n, out.all.size());
    return out;
  }();
  return index;
}

}  // namespace

uint32_t Generation() {
  static std::atomic<int> s_style{-1};
  static std::atomic<uint32_t> s_generation{1};
  const int style = CurrentStyle();
  const int old = s_style.exchange(style);
  if (old != style) {
    if (old >= 0) s_generation.fetch_add(1);
    REXLOG_INFO("AC6 glifos: iconos de {}", style == kOriginal ? "Xbox 360 (originales)" : kStyleDir[style]);
  }
  return s_generation.load();
}

int ActiveStyle() { return CurrentStyle(); }

bool IsGlyph(uint64_t content_hash) {
  const Index& index = GetIndex();
  return !index.all.empty() && index.all.count(content_hash) != 0;
}

std::shared_ptr<const remaster::Image> Find(uint64_t content_hash, uint32_t width, uint32_t height, uint32_t mips,
                                            uint32_t guest_format) {
  const Index& index = GetIndex();
  const Style style = CurrentStyle();
  if (style == kOriginal || index.all.empty()) return nullptr;
  const auto it = index.files[style].find(content_hash);
  if (it == index.files[style].end()) return nullptr;
  const std::string key = textures::BuildContentKey(content_hash, width, height, mips, guest_format);
  if (it->second.stem().string() != key) return nullptr;
  // Caché de lo leído (los iconos son pocos y pequeños); solo el hilo de grabación llega aquí.
  static std::map<std::filesystem::path, std::shared_ptr<const remaster::Image>> s_cache;
  if (const auto c = s_cache.find(it->second); c != s_cache.end()) return c->second;
  auto& out = s_cache[it->second];
  auto dds = std::make_shared<textures::DdsImageData>();
  std::string error;
  if (!textures::LoadDdsFromFile(it->second, *dds, &error)) {
    REXLOG_WARN("AC6 glifos: {}: {}", it->second.string(), error);
    return nullptr;
  }
  const uint32_t scale = width ? dds->width / width : 0;
  if (dds->is_cube || dds->depth_or_array_size != 1 || dds->mip_count != mips || dds->subresources.size() != mips ||
      scale < 1 || scale > 8 || dds->width != width * scale || dds->height != height * scale) {
    REXLOG_WARN("AC6 glifos: {} no cuadra con la textura {}x{} de {} niveles", it->second.string(), width, height, mips);
    return nullptr;
  }
  auto image = std::make_shared<remaster::Image>();
  image->dxgi_format = uint32_t(dds->format);
  image->width = dds->width;
  image->height = dds->height;
  for (const auto& s : dds->subresources) image->mips.push_back({s.data.data(), s.data.size(), s.row_pitch});
  image->owner = dds;
  out = image;
  return out;
}

}  // namespace ac6::vk::glyphs
