// Renderer Vulkan propio: texturas del juego (formatos, destilado de mipmaps, muestreadores, caché por huella) y su
// preparación para cada draw. Tipos y estado compartido en ac6_vk_internal.h. Código propio.
#include "ac6_vk_internal.h"
#include "ac6_vk_glyphs.h"

#include <plume_vulkan.h>

#include <condition_variable>
#include <mutex>
#include <thread>

REXCVAR_DECLARE(bool, ac6_performance_mode);

REXCVAR_DEFINE_INT32(ac6_vk_prepare_min_jobs, 2, "AC6/Vulkan",
                     "Texturas nuevas en un lote a partir de las que se preparan en paralelo.");
REXCVAR_DEFINE_INT32(ac6_vk_texture_reserve_mb, -1, "AC6/Vulkan",
                     "Video memory reserved at startup for the game's textures, in MB (-1 = by the card's VRAM, 0 = none; "
                     "avoids hitches when it grows)");
REXCVAR_DEFINE_BOOL(ac6_vk_texture_prepare, true, "AC6/Vulkan",
                    "Prepare a batch's new textures in parallel (untile and create) before recording it");

namespace ac6::vk::detail {

namespace {
// Grupo fijo de hilos para el trabajo de CPU del renderer (desenmarañar texturas, huellas). Antes cada
// llamada creaba y destruía tantos hilos como núcleos, por nivel de cada textura.
struct WorkPool {
  std::mutex submit;                 // una tanda a la vez
  std::mutex m;
  std::condition_variable wake, done;
  std::vector<std::thread> threads;
  const std::function<void(size_t)>* fn = nullptr;
  size_t count = 0;
  std::atomic<size_t> next{0};
  uint64_t generation = 0;
  uint32_t busy = 0;
  bool quit = false;
  WorkPool() {
    const uint32_t cores = std::max(1u, std::thread::hardware_concurrency());
    const uint32_t n = std::clamp(cores - 1, 1u, 31u);
    for (uint32_t i = 0; i < n; ++i) threads.emplace_back([this] { Loop(); });
    REXLOG_WARN("AC6 VK: {} hilos de trabajo para texturas ({} núcleos lógicos)", n + 1, cores);
  }
  ~WorkPool() {
    {
      std::lock_guard l(m);
      quit = true;
    }
    wake.notify_all();
    for (auto& t : threads) t.join();
  }
  static bool& InWorker() {
    thread_local bool in = false;
    return in;
  }
  void Drain() {
    for (size_t k; (k = next.fetch_add(1, std::memory_order_relaxed)) < count;) (*fn)(k);
  }
  void Loop() {
    InWorker() = true;
    uint64_t seen = 0;
    for (;;) {
      {
        std::unique_lock l(m);
        wake.wait(l, [&] { return quit || generation != seen; });
        if (quit) return;
        seen = generation;
        ++busy;
      }
      Drain();
      {
        std::lock_guard l(m);
        if (--busy == 0) done.notify_all();
      }
    }
  }
  void Run(size_t n, const std::function<void(size_t)>& f) {
    std::unique_lock s(submit, std::try_to_lock);
    if (!s.owns_lock() || InWorker() || threads.empty()) {
      for (size_t k = 0; k < n; ++k) f(k);
      return;
    }
    {
      std::lock_guard l(m);
      fn = &f;
      count = n;
      next.store(0, std::memory_order_relaxed);
      ++generation;
    }
    wake.notify_all();
    InWorker() = true;  // lo anidado dentro de f se hace en el hilo que llama
    Drain();
    InWorker() = false;
    std::unique_lock l(m);
    done.wait(l, [&] { return busy == 0; });
    fn = nullptr;
    count = 0;
  }
};
}  // namespace

void RunParallel(size_t n, const std::function<void(size_t)>& fn) {
  if (n <= 1) {
    if (n) fn(0);
    return;
  }
  static WorkPool pool;
  pool.Run(n, fn);
}

// Paso 13: formato de Vulkan de una textura de Xenos (tras intercambiar bytes; los componentes
// de Xenos van de X en los bits bajos, como en R8G8B8A8). nullopt: sin soportar todavía.
std::optional<plume::RenderFormat> TextureFormatOf(uint32_t format) {
  using F = plume::RenderFormat;
  switch (format) {
    case 2: case 8: case 9: return F::R8_UNORM;                // k_8, k_8_A, k_8_B
    case 10: return F::R8G8_UNORM;                             // k_8_8
    case 6: case 14: return F::R8G8B8A8_UNORM;                 // k_8_8_8_8(_A)
    case 7: return F::R10G10B10A2_UNORM;                       // k_2_10_10_10
    case 18: return F::BC1_UNORM;                              // k_DXT1
    case 19: return F::BC2_UNORM;                              // k_DXT2_3
    case 20: return F::BC3_UNORM;                              // k_DXT4_5
    case 49: return F::BC5_UNORM;                              // k_DXN
    case 59: return F::BC4_UNORM;                              // k_DXT5A
    case 24: return F::R16_UNORM;
    case 25: return F::R16G16_UNORM;
    case 26: return F::R16G16B16A16_UNORM;
    case 30: return F::R16_FLOAT;
    case 31: return F::R16G16_FLOAT;
    case 32: return F::R16G16B16A16_FLOAT;
    case 22: case 23: return F::R32_FLOAT;                     // k_24_8, k_24_8_FLOAT: profundidad a float al subir
    case 36: return F::R32_FLOAT;
    case 37: return F::R32G32_FLOAT;
    case 38: return F::R32G32B32A32_FLOAT;
    default: return std::nullopt;
  }
}

plume::RenderSwizzle SwizzleOf(uint32_t s) {
  using S = plume::RenderSwizzle;
  switch (s & 7) {
    case 0: return S::R;
    case 1: return S::G;
    case 2: return S::B;
    case 3: return S::A;
    case 4: return S::ZERO;
    default: return S::ONE;
  }
}

// Sampler de la constante de fetch (filtros y modos de borde), cacheado por su clave.
uint32_t GetSampler(Renderer& r, const rex::graphics::xenos::xe_gpu_texture_fetch_t& f) {
  using rex::graphics::xenos::ClampMode;
  using rex::graphics::xenos::TextureFilter;
  const uint64_t key = (uint64_t(f.dword_0 >> 10) & 0x1FF) | (uint64_t((f.dword_3 >> 19) & 0x1FF) << 9) |
                       (uint64_t(f.dword_5 & 3) << 18) | (uint64_t((f.dword_4 >> 2) & 0xFF) << 20) |
                       (uint64_t((f.dword_4 >> 12) & 0x3FF) << 28);
  if (const auto it = r.sampler_index.find(key); it != r.sampler_index.end()) return it->second;
  if (r.samplers.size() >= kSamplerDescriptors) return 0;
  auto address = [](ClampMode m) {
    switch (m) {
      case ClampMode::kRepeat: return plume::RenderTextureAddressMode::WRAP;
      case ClampMode::kMirroredRepeat: return plume::RenderTextureAddressMode::MIRROR;
      case ClampMode::kClampToBorder: return plume::RenderTextureAddressMode::BORDER;
      case ClampMode::kMirrorClampToEdge:
      case ClampMode::kMirrorClampToHalfway:
      case ClampMode::kMirrorClampToBorder: return plume::RenderTextureAddressMode::MIRROR_ONCE;
      default: return plume::RenderTextureAddressMode::CLAMP;
    }
  };
  auto filter = [](TextureFilter t) {
    return t == TextureFilter::kPoint ? plume::RenderFilter::NEAREST : plume::RenderFilter::LINEAR;
  };
  plume::RenderSamplerDesc d;
  d.addressU = address(f.clamp_x);
  d.addressV = address(f.clamp_y);
  d.addressW = address(f.clamp_z);
  d.magFilter = filter(f.mag_filter);
  d.minFilter = filter(f.min_filter);
  d.mipmapMode = f.mip_filter == TextureFilter::kPoint ? plume::RenderMipmapMode::NEAREST
                                                       : plume::RenderMipmapMode::LINEAR;
  uint32_t aniso = uint32_t(f.aniso_filter);
  // Anisotropía de los ajustes: solo texturas con mips y filtro lineal.
  const int32_t forced = REXCVAR_GET(anisotropic_override);
  if (forced > -1 && forced < 6 && f.mip_max_level > f.mip_min_level && f.mip_filter != TextureFilter::kBaseMap &&
      f.mag_filter == TextureFilter::kLinear && f.min_filter == TextureFilter::kLinear)
    aniso = uint32_t(forced);
  d.anisotropyEnabled = aniso >= 2 && aniso <= 5;
  d.maxAnisotropy = d.anisotropyEnabled ? (1u << (aniso - 1)) : 1;
  d.borderColor = (f.dword_5 & 3) == 0 ? plume::RenderBorderColor::TRANSPARENT_BLACK
                                       : plume::RenderBorderColor::OPAQUE_WHITE;
  d.mipLODBias = float(f.lod_bias) / 32.0f;
  d.minLOD = float(f.mip_min_level);
  d.maxLOD = f.mip_filter == TextureFilter::kBaseMap ? d.minLOD : float(std::max<uint32_t>(f.mip_max_level, f.mip_min_level));
  auto sampler = r.device->createSampler(d);
  if (!sampler) return 0;
  const uint32_t index = uint32_t(r.samplers.size());
  r.sets[kTexDims]->setSampler(index, sampler.get());
  r.samplers.push_back(std::move(sampler));
  r.sampler_index[key] = index;
  return index;
}
TextureShape ShapeOf(const rex::graphics::xenos::xe_gpu_texture_fetch_t& f, uint32_t dim) {
  using namespace rex::graphics;
  TextureShape t{};
  uint32_t w, h, d, base_page, mip_page, min_level, max_level;
  texture_util::GetSubresourcesFromFetchConstant(f, &w, &h, &d, &base_page, &mip_page, &min_level, &max_level);
  t.width = w + 1;
  t.height = h + 1;
  t.depth = dim == 1 ? (f.dimension == xenos::DataDimension::k3D ? d + 1 : 1) : 1;
  t.layers = dim == 2 ? 6 : 1;
  // GetSubresources anula la base si el nivel mínimo no es 0: aquí se sube siempre que exista.
  t.base_address = (uint32_t(f.base_address) & 0x1FFFF) << 12;
  t.mip_address = max_level ? mip_page << 12 : 0;
  t.levels = t.mip_address ? max_level + 1 : 1;
  t.layout = texture_util::GetGuestTextureLayout(f.dimension, f.pitch, t.width, t.height,
                                                 dim == 1 ? t.depth : t.layers, f.tiled != 0, f.format,
                                                 f.packed_mips != 0, t.base_address != 0, max_level);
  return t;
}

// Copia un nivel (todas sus caras o capas) de la memoria del juego, sin tiling y con los bytes ya
// intercambiados. Devuelve falso si se sale de la memoria.
bool UntileLevel(const rex::graphics::xenos::xe_gpu_texture_fetch_t& f, const TextureShape& t, uint32_t dim,
                 uint32_t level, const rex::graphics::FormatInfo& info, uint8_t* out) {
  using namespace rex::graphics;
  const uint32_t lw = std::max(t.width >> level, 1u), lh = std::max(t.height >> level, 1u),
                 ld = std::max(t.depth >> level, 1u);
  const uint32_t bw = (lw + info.block_width - 1) / info.block_width;
  const uint32_t bh = (lh + info.block_height - 1) / info.block_height;
  const uint32_t bpb = info.bytes_per_block();
  const uint32_t bpb_log2 = uint32_t(std::countr_zero(bpb));
  const uint32_t row_bytes = bw * bpb;
  const uint32_t stored = level ? std::min(level, t.layout.packed_level) : 0;
  const auto& lay = level ? t.layout.mips[stored] : t.layout.base;
  const uint64_t address = level ? uint64_t(t.mip_address) + t.layout.mip_offsets_bytes[stored] : t.base_address;
  if (address + lay.level_data_extent_bytes > kPhysicalMemorySize) return false;
  uint32_t px = 0, py = 0, pz = 0;
  if (f.packed_mips && level >= t.layout.packed_level)
    texture_util::GetPackedMipOffset(t.width, t.height, t.depth, f.format, level, px, py, pz);
  const uint8_t* base = g_memory->physical_membase() + address;
  const uint32_t pitch_blocks = lay.row_pitch_bytes / bpb;
  const uint32_t slices = dim == 1 ? ld : t.layers;
  const uint32_t endian = uint32_t(f.endianness);
  for (uint32_t layer = 0; layer < slices; ++layer) {
    const uint8_t* src = dim == 1 ? base : base + size_t(layer) * lay.array_slice_stride_bytes;
    uint8_t* dst = out + size_t(layer) * row_bytes * bh;
    ParallelBands(bh, 16, uint64_t(row_bytes) * bh, [&](uint32_t y0, uint32_t y1) {
    // Con tiling, cada fila se arma en un búfer local (en caché) y se copia entera: el destino puede ser
    // la memoria de subida, que no se debe leer (el cambio de orden de bytes de 8 y 16 bytes relee la fila).
    thread_local std::vector<uint8_t> tl_row;
    for (uint32_t y = y0; y < y1; ++y) {
      uint8_t* const out_row = dst + size_t(y) * row_bytes;
      uint8_t* row = out_row;
      if (f.tiled) {
        if (tl_row.size() < row_bytes) tl_row.resize(row_bytes);
        row = tl_row.data();
        // En el tiling 2D de Xenos, con la x alineada, cada tramo de 16 bytes de una fila es contiguo
        // (8 bloques como mucho): una dirección por tramo en vez de una por bloque. 3D: bloque a bloque.
        const uint32_t run = dim == 1 || bpb_log2 > 4 ? 1u : std::min(8u, 16u >> bpb_log2);
        for (uint32_t x = 0; x < bw;) {
          const uint32_t n = run > 1 && ((x + px) & (run - 1)) == 0 ? std::min(run, bw - x) : 1u;
          const int32_t off =
              dim == 1 ? texture_util::GetTiledOffset3D(int32_t(x + px), int32_t(y + py), int32_t(layer + pz), pitch_blocks,
                                                        lay.z_slice_stride_block_rows, bpb_log2)
                       : texture_util::GetTiledOffset2D(int32_t(x + px), int32_t(y + py), pitch_blocks, bpb_log2);
          if (bpb == 16 || bpb == 8) {
            std::memcpy(row + size_t(x) * bpb, src + off, size_t(n) * bpb);
          } else {
            CopySwapped(row + size_t(x) * bpb, src + off, size_t(n) * bpb, endian);
          }
          x += n;
        }
        if (bpb == 16 || bpb == 8) {
          if (endian == 1) {
            auto* q = reinterpret_cast<uint64_t*>(row);
            for (uint32_t i = 0; i < row_bytes / 8; ++i)
              q[i] = ((q[i] & 0x00FF00FF00FF00FFull) << 8) | ((q[i] >> 8) & 0x00FF00FF00FF00FFull);
          } else if (endian) {
            r_scratch.assign(row, row + row_bytes);
            CopySwapped(row, r_scratch.data(), row_bytes, endian);
          }
        }
        std::memcpy(out_row, row, row_bytes);
      } else {
        const uint8_t* from = src + (dim == 1 ? size_t(layer) * lay.z_slice_stride_block_rows * lay.row_pitch_bytes : 0);
        CopySwapped(row, from + size_t(y + py) * lay.row_pitch_bytes + size_t(px) * bpb, row_bytes, endian);
      }
    }
    });
  }
  return true;
}

// Depuración: detalle de un draw de rectángulos en la traza (estado y texturas que lee el PS).
void TraceRect(Renderer& r, bool done) {
  std::string t = fmt::format(
      "rect {}: VS 0x{:08X} PS 0x{:08X}, depth 0x{:08X}, máscara 0x{:X}, blend 0x{:08X}, color 0x{:X}, "
      "VTE 0x{:X}, recorte 0x{:X}, viewport z {} + {}", done ? "dibujado" : "SIN HACER", r.state[kStateVertexShader],
      r.state[kStatePixelShader], Reg(r, 0x2200), Reg(r, 0x2104), Reg(r, 0x2201), Reg(r, 0x2202), Reg(r, 0x2206),
      Reg(r, 0x2204), std::bit_cast<float>(Reg(r, 0x2114)), std::bit_cast<float>(Reg(r, 0x2113)));
  auto cf = [&](uint32_t word) { return std::bit_cast<float>(r.consts[word]); };
  t += fmt::format("; VS c0 ({:.3g},{:.3g},{:.3g},{:.3g}) c1 ({:.3g},{:.3g},{:.3g},{:.3g}) PS c0 ({:.3g},{:.3g},{:.3g},{:.3g})"
                   " constantes {}", cf(0), cf(1), cf(2), cf(3), cf(4), cf(5), cf(6), cf(7), cf(1024), cf(1025),
                   cf(1026), cf(1027), r.have_consts ? "sí" : "NO");
  t += fmt::format("; VS c101 ({:.5g},{:.5g},{:.5g},{:.5g}) c102 ({:.5g},{:.5g})", cf(404), cf(405), cf(406), cf(407), cf(408), cf(409));
  t += fmt::format("; vp x {}*{} y {}*{}, scissor 0x{:08X}-0x{:08X}, ventana 0x{:08X}", RegF(r, 0x2110), RegF(r, 0x210F),
                   RegF(r, 0x2112), RegF(r, 0x2111), Reg(r, 0x2081), Reg(r, 0x2082), Reg(r, 0x2080));
  for (const VertexAttribute& a : r.draw_attributes) {
    t += fmt::format("; in loc {} uso {} enlace {} +{} fmt {} dir 0x{:08X}", a.location, a.usage, a.binding, a.offset,
                     uint32_t(a.format), a.binding < r.draw_bindings.size() ? r.draw_bindings[a.binding].guest : 0);
    if (a.binding < r.draw_bindings.size() && r.draw_bindings[a.binding].guest && g_memory) {
      const VertexBinding& b = r.draw_bindings[a.binding];
      for (uint32_t k = 0; k < 3; ++k) {
        uint8_t tmp[16];
        CopySwapped(tmp, g_memory->physical_membase() + b.guest + uint64_t(k) * b.stride + a.offset, 16, b.endian);
        float v[2];
        std::memcpy(v, tmp, 8);
        t += fmt::format(" ({:.3g},{:.3g})", v[0], v[1]);
      }
    }
  }
  if (const auto* ps = FindShader(r, r.state[kStatePixelShader])) {
    t += fmt::format(", PS {:016X}", ps->hash);
    for (const shaders::TextureUse& u : ps->textures) {
      if (u.slot >= 32) continue;
      rex::graphics::xenos::xe_gpu_texture_fetch_t f;
      std::memcpy(&f, &r.state[kStateFetch + 6 * u.slot], sizeof(f));
      const uint32_t base = (uint32_t(f.base_address) << 12) & 0x1FFFFFFFu;
      const auto res = r.resolved.find(base);
      t += fmt::format("; t{} dim {} 0x{:08X} {}x{} fmt {}{}", u.slot, u.dimension, base, f.size_2d.width + 1,
                       f.size_2d.height + 1, uint32_t(f.format),
                       res != r.resolved.end() ? fmt::format(" (resolve {}x{})", res->second.width, res->second.height)
                                               : std::string(" (memoria)"));
    }
  }
  TraceEvent(r, t);
}

uint32_t DxgiOf(plume::RenderFormat f) {
  using F = plume::RenderFormat;
  switch (f) {
    case F::R8_UNORM: return 61;
    case F::R8G8_UNORM: return 49;
    case F::R8G8B8A8_UNORM: return 28;
    case F::B8G8R8A8_UNORM: return 87;
    case F::BC1_UNORM: return 71;
    case F::BC2_UNORM: return 74;
    case F::BC3_UNORM: return 77;
    case F::BC4_UNORM: return 80;
    case F::BC5_UNORM: return 83;
    default: return 0;
  }
}

// Sitio de `bytes` en un trozo de subida vigente este cuadro; puntero válido solo hasta la próxima llamada.
std::pair<StagingChunk*, uint64_t> AllocStaging(Renderer& r, uint64_t bytes) {
  constexpr uint64_t kChunk = 16ull << 20;
  StagingChunk* best = nullptr;
  for (StagingChunk& c : r.staging) {
    if (c.frame != r.frame_number) {
      if (c.frame + kFrameSlots > r.frame_number || c.size < bytes) continue;
      if (!best || (best->frame != r.frame_number && c.size < best->size)) best = &c;
    } else if (((c.used + 255) & ~255ull) + bytes <= c.size) {
      best = &c;
      break;
    }
  }
  if (!best) {
    StagingChunk c;
    c.size = std::max(kChunk, bytes);
    c.buffer = r.device->createBuffer(plume::RenderBufferDesc::UploadBuffer(c.size));
    c.map = c.buffer ? static_cast<uint8_t*>(c.buffer->map()) : nullptr;
    if (!c.map) return {nullptr, 0};
    r.staging.push_back(std::move(c));
    best = &r.staging.back();
  } else if (best->frame != r.frame_number) {
    best->used = 0;
  }
  best->frame = r.frame_number;
  const uint64_t at = (best->used + 255) & ~255ull;
  best->used = at + bytes;
  return {best, at};
}

namespace {
// Formato del anfitrión de una constante de fetch (X con signo: el formato con signo correspondiente).
std::optional<plume::RenderFormat> HostTextureFormat(const rex::graphics::xenos::xe_gpu_texture_fetch_t& f) {
  auto vk_format = TextureFormatOf(uint32_t(f.format));
  if (vk_format && (f.dword_0 & 0xC) == 0x4) {
    using F = plume::RenderFormat;
    switch (*vk_format) {
      case F::R8_UNORM: vk_format = F::R8_SNORM; break;
      case F::R8G8_UNORM: vk_format = F::R8G8_SNORM; break;
      case F::R8G8B8A8_UNORM: vk_format = F::R8G8B8A8_SNORM; break;
      case F::R16_UNORM: vk_format = F::R16_SNORM; break;
      case F::R16G16_UNORM: vk_format = F::R16G16_SNORM; break;
      case F::R16G16B16A16_UNORM: vk_format = F::R16G16B16A16_SNORM; break;
      case F::BC4_UNORM: vk_format = F::BC4_SNORM; break;
      case F::BC5_UNORM: vk_format = F::BC5_SNORM; break;
      default: break;
    }
  }
  return vk_format;
}

// Posición de cada nivel en la subida (todos seguidos, alineados a 16) y total de bytes.
uint64_t LevelOffsets(const TextureShape& shape, const rex::graphics::FormatInfo& info, uint32_t out_width,
                      uint32_t out_height, std::array<uint64_t, 16>& offsets) {
  const uint32_t bpb = info.bytes_per_block();
  uint64_t bytes = 0;
  for (uint32_t l = 0; l < shape.levels; ++l) {
    offsets[l] = bytes;
    const uint32_t lw = std::max(out_width >> l, 1u), lh = std::max(out_height >> l, 1u);
    const uint64_t slice = uint64_t((lw + info.block_width - 1) / info.block_width) *
                           ((lh + info.block_height - 1) / info.block_height) * bpb;
    bytes += slice * shape.layers * std::max(shape.depth >> l, 1u);
    bytes = (bytes + 15) & ~15ull;
  }
  return bytes;
}

// Imagen y vista de Vulkan de una textura del juego (se puede llamar desde varios hilos a la vez).
bool CreateGuestImage(Renderer& r, const rex::graphics::xenos::xe_gpu_texture_fetch_t& f, uint32_t dim,
                      const TextureShape& shape, plume::RenderFormat vk_format, uint32_t out_width,
                      uint32_t out_height, std::unique_ptr<plume::RenderTexture>& texture,
                      std::unique_ptr<plume::RenderTextureView>& view) {
  const bool cube = dim == 2;
  auto desc = dim == 1 ? plume::RenderTextureDesc::Texture3D(shape.width, shape.height, shape.depth, shape.levels, vk_format)
                       : plume::RenderTextureDesc::Texture2D(out_width, out_height, shape.levels, vk_format);
  desc.arraySize = shape.layers;
  if (cube) desc.flags = plume::RenderTextureFlag::CUBE;
  // En el pool reservado; si no cabe o el tipo de memoria no sirve, como siempre.
  if (r.texture_pool) texture = r.texture_pool->createTexture(desc);
  if (texture && !static_cast<plume::VulkanTexture*>(texture.get())->vk) texture.reset();  // plume no devuelve nulo
  if (!texture) texture = r.device->createTexture(desc);
  if (!texture) return false;
  plume::RenderTextureViewDesc vd = cube ? plume::RenderTextureViewDesc::TextureCube(vk_format)
                                    : dim == 1 ? plume::RenderTextureViewDesc::Texture3D(vk_format)
                                         : plume::RenderTextureViewDesc::Texture2D(vk_format);
  const uint32_t sw = (f.dword_3 >> 1) & 0xFFF;
  vd.componentMapping = plume::RenderComponentMapping(SwizzleOf(sw), SwizzleOf(sw >> 3), SwizzleOf(sw >> 6),
                                                      SwizzleOf(sw >> 9));
  view = texture->createTextureView(vd);
  return view != nullptr;
}

// ¿Puede una textura nueva prepararse entera fuera de GetTexture? No si puede tocarle la remasterización, un mod
// o el volcado (dependen de la huella y del orden), ni si es de profundidad (se convierte tras quitar el tiling).
bool CanPrepareTexture(const rex::graphics::xenos::xe_gpu_texture_fetch_t& f, uint32_t dim, const TextureShape& shape) {
  if (uint32_t(f.format) == 22 || uint32_t(f.format) == 23) return false;
  if (dim == 0 && shape.layers == 1 && (remaster::ReplaceActive() || remaster::DumpActive()))  // HD: se mira en el lote
    return false;
  return true;
}
}  // namespace

// Paso 13: textura de una constante de fetch (cacheada por su descripción y comprobada con XXH3
// una vez por cuadro). Devuelve el índice de descriptor (0: textura negra).
uint32_t GetTexture(Renderer& r, const rex::graphics::xenos::xe_gpu_texture_fetch_t& f, uint32_t dim) {
  using namespace rex::graphics;
  if (f.type != xenos::FetchConstantType::kTexture) {
    ++r.tex_bad;
    return 0;
  }
  bool break_resolve = false;
  r.tex_scaled = false;
  if (dim == 0) {
    const auto res = r.resolved.find((uint32_t(f.base_address) << 12) & 0x1FFFFFFFu);
    if (res != r.resolved.end() && res->second.texture) {
      auto& d = res->second;
      bool valid = true;
      if (d.guest_bytes && d.checked_frame != r.frame_number) {
        d.checked_frame = r.frame_number;
        valid = SampleHash(g_memory->physical_membase() + d.guest_base, d.guest_bytes) == d.sample;
      }
      if (!valid) {  // la CPU escribió otra imagen ahí (vídeo, carga): manda la memoria
        RetireResolved(r, d);
        if (const auto alternate = r.resolve_alternates.find(res->first); alternate != r.resolve_alternates.end()) {
          RetireResolved(r, alternate->second);
          r.resolve_alternates.erase(alternate);
        }
        r.resolved.erase(res);
        if (++r.resolve_overwritten <= 20)
          REXLOG_WARN("AC6 VK resolve: la CPU reescribió 0x{:08X}; se usa la memoria",
                      (uint32_t(f.base_address) << 12) & 0x1FFFFFFFu);
        break_resolve = true;
      }
      if (!break_resolve) {
      res->second.used_frame = r.frame_number;
      ++r.tex_from_resolve;
      ++res->second.reads;
      r.tex_scaled = true;
      return ResolvedView(r, res->second, (f.dword_3 >> 1) & 0xFFF);
      }
    }
  }
  const auto vk_format = HostTextureFormat(f);
  const FormatInfo* info = FormatInfo::Get(uint32_t(f.format));
  if (!vk_format || !info ) {
    static std::unordered_set<uint32_t> s_logged;
    if (s_logged.size() < 32 && s_logged.insert(uint32_t(f.format) | (dim << 8)).second)
      REXLOG_WARN("AC6 VK texturas: formato {} ({}) sin soportar en dimensión {}", uint32_t(f.format),
                  info ? info->name : "?", dim);
    ++r.tex_unsupported;
    return 0;
  }
  const bool cube = dim == 2;
  if (!f.base_address && !f.mip_address) {
    ++r.tex_bad;
    return 0;
  }
  // Clave: dirección, formato, tamaño, pitch/tiling, swizzle y dimensión (no el sampler).
  const uint32_t key_words[5] = {f.dword_0 & 0xFFC003FCu, f.dword_1, f.dword_2, (f.dword_3 >> 1) & 0xFFF,
                                 (f.dword_5 & 0xFFFFFE00u) | dim | (uint32_t(f.mip_max_level) << 2)};
  const uint64_t key = XXH3_64bits(key_words, sizeof(key_words));
  GuestTexture& t = r.textures[key];
  t.used_frame = r.frame_number;
  if (t.texture && t.checked_frame == r.frame_number) return t.descriptor;
  t.checked_frame = r.frame_number;
  const TextureShape shape = ShapeOf(f, dim);
  if (t.texture && t.hd_pending && (r.frame_number & 3) == 0) {  // ¿llegó ya la HD? Entonces se rehace
    bool pending = false;
    if (remaster::Find(t.hash, shape.width, shape.height, uint32_t(f.mip_max_level) + 1, uint32_t(f.format), &pending)) {
      t.hash = ~t.hash;
      t.recheck = true;
    }
    t.hd_pending = pending;
  }
  if (t.texture && t.glyph_generation && t.glyph_generation != glyphs::Generation()) {  // cambió el mando
    t.hash = ~t.hash;
    t.recheck = true;
  }
  const uint32_t width = shape.width, height = shape.height, layers = shape.layers;
  const uint32_t base_size = shape.base_address ? shape.layout.base.level_data_extent_bytes : 0;
  const uint32_t mip_size = shape.mip_address ? shape.layout.mips_total_extent_bytes : 0;
  const uint32_t base_address = shape.base_address;
  if (base_size > (64u << 20) || uint64_t(base_address) + base_size > kPhysicalMemorySize ||
      uint64_t(shape.mip_address) + mip_size > kPhysicalMemorySize || (!base_size && !mip_size)) {
    ++r.tex_bad;
    return 0;
  }
  const uint8_t* guest = g_memory->physical_membase() + base_address;
  const uint8_t* guest_mips = g_memory->physical_membase() + shape.mip_address;
  // Las texturas estables (sin cambios en 60 cuadros) solo se comprueban enteras uno de cada 8
  // cuadros, escalonadas por su clave; en los demás, una muestra de 3 trozos de 1 KB (principio,
  // centro y final). Si la muestra cambia, se comprueba entera en el acto.
  uint64_t sample = base_size ? SampleHash(guest, base_size) : 0;
  if (mip_size) sample ^= SampleHash(guest_mips, mip_size) * 0x9E3779B97F4A7C15ull;
  const bool stable = t.texture && r.frame_number - t.changed_frame > 60;
  if (stable && sample == t.sample && !t.recheck) {
    // Comprobación entera: 1 de cada 8 cuadros, 1 de 16 tras 10 s sin cambios y, con el modo rendimiento (17/12/2026),
    // 1 de 64 tras un minuto: el hilo del comprobador hacía el hash de ~15 MB por cuadro (4 % de las muestras).
    const uint64_t calm = r.frame_number - t.changed_frame;
    const uint64_t every = calm > 3600 && REXCVAR_GET(ac6_performance_mode) ? 63 : calm > 600 ? 15 : 7;
    if (((key ^ r.frame_number) & every) == 0)
      r.checker.Push({key, guest, guest_mips, base_size, mip_size, t.hash, false});
    ++r.tex_sampled;
    return t.descriptor;
  }
  // La misma huella que usa la remasterización: así no se recorre dos veces una textura nueva.
  using TexClock = std::chrono::steady_clock;
  auto tex_lap = [&r, at = TexClock::now()](int i) mutable {
    const auto now = TexClock::now();
    r.tex_us[i] += std::chrono::duration_cast<std::chrono::microseconds>(now - at).count();
    at = now;
  };
  uint64_t hash = 0;
  bool prehashed = false;
  Renderer::PreHash prepared{};
  if (const auto pre = r.tex_prehash.find(key); pre != r.tex_prehash.end()) {
    Renderer::PreHash& p = pre->second;
    prehashed = !t.texture && p.base_address == base_address && p.base_size == base_size &&
                p.mip_address == shape.mip_address && p.mip_size == mip_size;
    hash = p.hash;
    if (prehashed) prepared = std::move(p);
    r.tex_prehash.erase(pre);
  }
  // Preparada entera en PrefetchTextures: niveles ya en la subida e imagen ya creada. Vale si el trozo de subida
  // sigue reservado (no han pasado kFrameSlots cuadros desde que se reservó) y queda descriptor libre.
  if (prehashed && prepared.texture && r.frame_number < prepared.staging_frame + kFrameSlots &&
      !r.free_descriptors[dim].empty()) {
    for (StagingChunk& c : r.staging)
      if (c.buffer.get() == prepared.staging) {
        c.frame = std::max(c.frame, r.frame_number);  // la copia se graba en este cuadro
        t.recheck = false;
        t.sample = sample;
        t.changed_frame = r.frame_number;
        t.texture = std::move(prepared.texture);
        t.view = std::move(prepared.view);
        tex_lap(0);
        const uint32_t bpb = info->bytes_per_block();
        std::array<uint64_t, 16> offsets{};
        LevelOffsets(shape, *info, width, height, offsets);
        plume::RenderCommandList& list = r.List();
        list.barriers(plume::RenderBarrierStage::COPY,
                      plume::RenderTextureBarrier(t.texture.get(), plume::RenderTextureLayout::COPY_DEST));
        for (uint32_t l = 0; l < shape.levels; ++l) {
          const uint32_t lw = std::max(width >> l, 1u), lh = std::max(height >> l, 1u), ld = std::max(shape.depth >> l, 1u);
          const uint32_t bw = (lw + info->block_width - 1) / info->block_width;
          const uint32_t bh = (lh + info->block_height - 1) / info->block_height;
          for (uint32_t layer = 0; layer < layers; ++layer)
            list.copyTextureRegion(plume::RenderTextureCopyLocation::Subresource(t.texture.get(), l, layer),
                                   plume::RenderTextureCopyLocation::PlacedFootprint(
                                       prepared.staging, *vk_format, lw, lh, ld, bw * info->block_width,
                                       prepared.staging_at + offsets[l] + uint64_t(layer) * bw * bh * bpb));
        }
        list.barriers(plume::RenderBarrierStage::GRAPHICS,
                      plume::RenderTextureBarrier(t.texture.get(), plume::RenderTextureLayout::SHADER_READ));
        t.dim = dim;
        t.descriptor = r.free_descriptors[dim].back();
        r.free_descriptors[dim].pop_back();
        r.sets[dim]->setTexture(t.descriptor, t.texture.get(), plume::RenderTextureLayout::SHADER_READ, t.view.get());
        t.hash = hash;
        t.base_address = base_address;
        t.base_bytes = base_size;
        r.tex_hashed_bytes += base_size + mip_size;
        r.tex_uploaded_bytes += prepared.staging_bytes;
        t.bytes = prepared.staging_bytes;
        ++r.tex_created;
        ++r.tex_prepared;
        tex_lap(5);
        return t.descriptor;
      }
  }
  prepared.view.reset();  // no sirvió: se hace aquí como siempre (la vista antes que su imagen)
  prepared.texture.reset();
  if (!prehashed) {
    hash = base_size ? XXH3_64bits(guest, base_size) : 0;
    if (mip_size) hash = XXH3_64bits_withSeed(guest_mips, mip_size, hash);
  }
  r.tex_hashed_bytes += base_size + mip_size;
  t.recheck = false;
  t.sample = sample;
  tex_lap(0);
  if (t.texture && t.hash == hash) return t.descriptor;
  t.changed_frame = r.frame_number;
  if (t.texture) {
    r.retired_textures.push_back({std::move(t.texture), std::move(t.view), t.descriptor, t.dim, r.frame_number});
    t.descriptor = 0;
  }
  if (r.free_descriptors[dim].empty()) {
    ++r.tex_bad;
    return 0;
  }
  // Datos a un búfer de subida temporal (se retira con el cuadro): todos los niveles seguidos.
  const uint32_t bpb = info->bytes_per_block();
  // Remasterización: el mismo contenido en alta resolución, con el formato del anfitrión.
  std::shared_ptr<const remaster::Image> hd;
  uint64_t content = 0;
  if (dim == 0 && layers == 1 && (remaster::Active() || remaster::ReplaceActive() || remaster::DumpActive())) {
    content = hash;
    if (remaster::Active())
      hd = remaster::Find(content, width, height, uint32_t(f.mip_max_level) + 1, uint32_t(f.format), &t.hd_pending);
    if (hd && (DxgiOf(*vk_format) != hd->dxgi_format || hd->mips.size() != shape.levels)) {
      static std::unordered_set<uint64_t> s_bad;
      if (s_bad.size() < 16 && s_bad.insert(content).second)
        REXLOG_WARN("AC6 VK remaster: {:016X} no cuadra (DXGI {} y {}; {} y {} niveles)", content, hd->dxgi_format,
                    DxgiOf(*vk_format), hd->mips.size(), shape.levels);
      hd.reset();
    }
  }
  t.glyph_generation = 0;
  if (dim == 0 && layers == 1 && glyphs::IsGlyph(hash)) {  // icono de botón: el del mando manda sobre la HD
    t.glyph_generation = glyphs::Generation();
    if (auto g = glyphs::Find(hash, width, height, uint32_t(f.mip_max_level) + 1, uint32_t(f.format))) {
      if (DxgiOf(*vk_format) == g->dxgi_format && g->mips.size() == shape.levels) hd = std::move(g);
    }
  }
  if (dim == 0 && layers == 1 && shape.levels == 1) {  // HD hecha por el port (silueta del HUD de los aviones del mod)
    if (auto dyn = remaster::FindDynamic(hash)) {
      const uint32_t k = width ? dyn->width / width : 0;
      if (DxgiOf(*vk_format) == dyn->dxgi_format && dyn->mips.size() == 1 && k >= 1 && k <= 8 &&
          dyn->width == width * k && dyn->height == height * k)
        hd = std::move(dyn);
    }
  }
  const bool signed_format = (f.dword_0 & 0xC) == 0x4;
  if (dim == 0 && layers == 1 && remaster::ReplaceActive()) {  // un mod manda sobre la remasterización
    if (auto mod = remaster::FindReplacement(f, signed_format, DxgiOf(*vk_format), width, height, shape.levels, content))
      hd = std::move(mod);
  }
  const uint32_t out_width = hd ? hd->width : width, out_height = hd ? hd->height : height;
  tex_lap(1);
  uint64_t bytes = 0;
  std::array<uint64_t, 16> offsets{};
  for (uint32_t l = 0; l < shape.levels; ++l) {
    offsets[l] = bytes;
    const uint32_t lw = std::max(out_width >> l, 1u), lh = std::max(out_height >> l, 1u);
    const uint64_t slice = uint64_t((lw + info->block_width - 1) / info->block_width) *
                           ((lh + info->block_height - 1) / info->block_height) * bpb;
    bytes += slice * layers * std::max(shape.depth >> l, 1u);
    bytes = (bytes + 15) & ~15ull;
  }
  const auto [staging, staging_at] = AllocStaging(r, bytes);
  tex_lap(2);
  uint8_t* map = staging ? staging->map + staging_at : nullptr;
  if (!map) {
    ++r.tex_bad;
    return 0;
  }
  // Directo a la memoria de subida, salvo si hay que releer los datos (conversión de profundidad o volcado).
  const bool depth_texture = uint32_t(f.format) == 22 || uint32_t(f.format) == 23;
  const bool via_scratch = depth_texture || (!hd && dim == 0 && layers == 1 && base_size && remaster::DumpActive());
  if (via_scratch && r.untile_scratch.size() < bytes) r.untile_scratch.resize(size_t(bytes));
  uint8_t* const fill = via_scratch ? r.untile_scratch.data() : map;
  for (uint32_t l = 0; hd && l < shape.levels; ++l) {
    const uint32_t row = (std::max(out_width >> l, 1u) + info->block_width - 1) / info->block_width * bpb;
    const uint32_t rows = (std::max(out_height >> l, 1u) + info->block_height - 1) / info->block_height;
    const remaster::Mip& m = hd->mips[l];
    for (uint32_t y = 0; y < rows && size_t(y) * m.row_pitch + std::min(row, m.row_pitch) <= m.size; ++y)
      std::memcpy(fill + offsets[l] + size_t(y) * row, m.data + size_t(y) * m.row_pitch,
                  std::min(row, m.row_pitch));
  }
  const auto untile_t0 = TexClock::now();
  for (uint32_t l = 0; !hd && l < shape.levels; ++l)
    if (l || base_size) UntileLevel(f, shape, dim, l, *info, fill + offsets[l]);
  if (!hd) {
    const double ms = std::chrono::duration<double, std::milli>(TexClock::now() - untile_t0).count();
    static int s_logged = 0;
    if (ms >= 8.0 && s_logged < 40) {
      ++s_logged;
      REXLOG_WARN("AC6 VK textura lenta en el hilo de grabación: {}x{}x{} formato {} dim {}, {:.1f} MB, {:.1f} ms (preparada antes: {})",
                  width, height, shape.levels, uint32_t(f.format), dim, bytes / 1048576.0, ms, prehashed ? "huella" : "no");
    }
  }
  // Profundidad del juego leída de memoria (k_24_8 / k_24_8_FLOAT): la Z va en los 24 bits altos y el stencil
  // en los 8 bajos. Se pasa a R32_FLOAT, el mismo valor que deja el resolve de profundidad propio.
  if (!hd && depth_texture) {
    uint8_t* p = r.untile_scratch.data();
    const bool is_float = uint32_t(f.format) == 23;
    for (uint64_t i = 0; i + 4 <= bytes; i += 4) {
      uint32_t w;
      std::memcpy(&w, p + i, 4);
      const float z = is_float ? rex::graphics::xenos::Float20e4To32(w >> 8) : rex::graphics::xenos::UNorm24To32(w >> 8);
      std::memcpy(p + i, &z, 4);
    }
  }
  if (remaster::DumpActive()) {
    static bool s_said = false;
    if (!s_said) {
      s_said = true;
      REXLOG_WARN("AC6 VK volcado: activo (primera textura {}x{}, dim {}, hd {})", width, height, dim, hd ? 1 : 0);
    }
  }
  if (!hd && dim == 0 && layers == 1 && base_size && remaster::DumpActive()) {
    std::vector<remaster::Mip> mips;
    for (uint32_t l = 0; l < shape.levels; ++l) {
      const uint32_t row = (std::max(width >> l, 1u) + info->block_width - 1) / info->block_width * bpb;
      const uint32_t rows = (std::max(height >> l, 1u) + info->block_height - 1) / info->block_height;
      mips.push_back({r.untile_scratch.data() + offsets[l], size_t(row) * rows, row});
    }
    remaster::Dump(f, signed_format, DxgiOf(*vk_format), width, height, content, mips, r.frame_number);
  }
  tex_lap(3);
  if (via_scratch) ParallelBands(uint32_t((bytes + 0xFFFFF) >> 20), 1, bytes > (4u << 20) ? bytes : 0, [&](uint32_t a, uint32_t b) {
    const size_t from = size_t(a) << 20, to = std::min(size_t(b) << 20, size_t(bytes));
    std::memcpy(map + from, r.untile_scratch.data() + from, to - from);
  });
  tex_lap(4);
  if (!CreateGuestImage(r, f, dim, shape, *vk_format, out_width, out_height, t.texture, t.view)) {
    t.view.reset();
    t.texture.reset();
    ++r.tex_bad;
    return 0;
  }
  plume::RenderCommandList& list = r.List();
  list.barriers(plume::RenderBarrierStage::COPY,
                plume::RenderTextureBarrier(t.texture.get(), plume::RenderTextureLayout::COPY_DEST));
  for (uint32_t l = 0; l < shape.levels; ++l) {
    const uint32_t lw = std::max(out_width >> l, 1u), lh = std::max(out_height >> l, 1u), ld = std::max(shape.depth >> l, 1u);
    const uint32_t bw = (lw + info->block_width - 1) / info->block_width;
    const uint32_t bh = (lh + info->block_height - 1) / info->block_height;
    for (uint32_t layer = 0; layer < layers; ++layer)
      list.copyTextureRegion(plume::RenderTextureCopyLocation::Subresource(t.texture.get(), l, layer),
                             plume::RenderTextureCopyLocation::PlacedFootprint(
                                 staging->buffer.get(), *vk_format, lw, lh, ld, bw * info->block_width,
                                 staging_at + offsets[l] + uint64_t(layer) * bw * bh * bpb));
  }
  list.barriers(plume::RenderBarrierStage::GRAPHICS,
                plume::RenderTextureBarrier(t.texture.get(), plume::RenderTextureLayout::SHADER_READ));
  t.dim = dim;
  t.descriptor = r.free_descriptors[dim].back();
  r.free_descriptors[dim].pop_back();
  r.sets[dim]->setTexture(t.descriptor, t.texture.get(), plume::RenderTextureLayout::SHADER_READ, t.view.get());
  t.hash = hash;
  t.base_address = base_address;
  t.base_bytes = base_size;
  r.tex_uploaded_bytes += bytes;
  t.bytes = bytes;
  ++r.tex_created;
  tex_lap(5);
  return t.descriptor;
}

// Al entrar en una misión, un lote trae ~150 texturas nuevas (~140 MB). Una tras otra en el hilo de grabación
// costaban ~200 ms (huella ~15, quitar el tiling ~75, crear imagen y vista ~95). Aquí se juntan las texturas del
// lote que aún no existen y se preparan en paralelo, una por hilo: huella, niveles sin tiling directamente en la
// memoria de subida y su imagen y vista de Vulkan (VMA y el dispositivo admiten varios hilos). GetTexture las toma
// si la textura sigue en el mismo sitio y con la misma huella; si no, se descartan.
void PrefetchTextures(Renderer& r, const std::vector<Cmd>& cmds, const uint32_t* payload) {
  using namespace rex::graphics;
  const uint32_t kMinJobs = uint32_t(std::max(1, REXCVAR_GET(ac6_vk_prepare_min_jobs)));  // 2-7 también compensa (pico al empezar a volar)
  struct Job {
    uint64_t key;
    const uint8_t* base;
    const uint8_t* mips;
    Renderer::PreHash pre;
    xenos::xe_gpu_texture_fetch_t f;
    uint32_t dim;
    TextureShape shape;
    plume::RenderFormat format;
    const FormatInfo* info;
    uint8_t* map = nullptr;  // destino en la subida (nulo: solo la huella)
    std::array<uint64_t, 16> offsets{};
  };
  std::vector<Job> jobs;
  std::unordered_set<uint64_t> seen;
  uint64_t total = 0;
  r.tex_prehash.clear();
  if (!payload) return;
  for (const Cmd& c : cmds) {
    if (c.type != CmdType::kDraw || c.payload == kNoPayload) continue;
    const uint32_t* s = payload + c.payload;
    for (const uint32_t object : {s[kStateVertexShader], s[kStatePixelShader]}) {
      if (!object) continue;
      auto it = r.shader_cache.find(object);
      if (it == r.shader_cache.end()) {  // como FindShader, pero sin esperar traducciones
        auto t = shaders::FindObject(object, 0);
        if (!t) continue;
        it = r.shader_cache.emplace(object, std::move(t)).first;
      }
      if (!it->second || !it->second->ok) continue;
      for (const shaders::TextureUse& u : it->second->textures) {
        if (u.slot >= 32 || u.dimension == 0) continue;
        const uint32_t dim = u.dimension - 1;
        uint32_t w[6];
        for (uint32_t i = 0; i < 6; ++i) w[i] = __builtin_bswap32(s[kStateFetch + 6 * u.slot + i]);
        xenos::xe_gpu_texture_fetch_t f;
        std::memcpy(&f, w, sizeof(f));
        if (f.type != xenos::FetchConstantType::kTexture || (!f.base_address && !f.mip_address)) continue;
        if (dim == 0 && r.resolved.count((uint32_t(f.base_address) << 12) & 0x1FFFFFFFu)) continue;
        const auto format = HostTextureFormat(f);
        const FormatInfo* info = FormatInfo::Get(uint32_t(f.format));
        if (!format || !info) continue;
        const uint32_t key_words[5] = {f.dword_0 & 0xFFC003FCu, f.dword_1, f.dword_2, (f.dword_3 >> 1) & 0xFFF,
                                       (f.dword_5 & 0xFFFFFE00u) | dim | (uint32_t(f.mip_max_level) << 2)};
        const uint64_t key = XXH3_64bits(key_words, sizeof(key_words));
        if (!seen.insert(key).second) continue;
        if (const auto t = r.textures.find(key); t != r.textures.end() && t->second.texture) continue;
        const TextureShape shape = ShapeOf(f, dim);
        const uint32_t base_size = shape.base_address ? shape.layout.base.level_data_extent_bytes : 0;
        const uint32_t mip_size = shape.mip_address ? shape.layout.mips_total_extent_bytes : 0;
        if (base_size > (64u << 20) || uint64_t(shape.base_address) + base_size > kPhysicalMemorySize ||
            uint64_t(shape.mip_address) + mip_size > kPhysicalMemorySize || (!base_size && !mip_size))
          continue;
        Job& j = jobs.emplace_back();
        j.key = key;
        j.base = g_memory->physical_membase() + shape.base_address;
        j.mips = g_memory->physical_membase() + shape.mip_address;
        j.pre.base_address = shape.base_address;
        j.pre.base_size = base_size;
        j.pre.mip_address = shape.mip_address;
        j.pre.mip_size = mip_size;
        j.f = f;
        j.dim = dim;
        j.shape = shape;
        j.format = *format;
        j.info = info;
        total += base_size + mip_size;
      }
    }
  }
  if (jobs.size() < kMinJobs) return;  // lo normal en vuelo: nada que adelantar
  // Las grandes primero: que la última en repartirse no sea una de 16 MB (los hilos acaban a la vez).
  std::sort(jobs.begin(), jobs.end(), [](const Job& x, const Job& y) {
    return x.pre.base_size + x.pre.mip_size > y.pre.base_size + y.pre.mip_size;
  });
  // 1) Huellas en paralelo (todas). Con la remasterización activa hacen falta antes de decidir: solo se prepara
  //    entera la textura sin versión HD (la mayoría; antes se dejaban todas para el hilo de grabación, ~90 ms al
  //    empezar a volar).
  ParallelBands(uint32_t(jobs.size()), 1, total, [&](uint32_t a, uint32_t b) {
    for (uint32_t i = a; i < b; ++i) {
      Job& j = jobs[i];
      uint64_t h = j.pre.base_size ? XXH3_64bits(j.base, j.pre.base_size) : 0;
      if (j.pre.mip_size) h = XXH3_64bits_withSeed(j.mips, j.pre.mip_size, h);
      j.pre.hash = h;
    }
  });
  // 2) Sitio en la subida, imagen y vista para las que se pueden preparar enteras (aquí, en este hilo: AllocStaging
  //    no es paralelo y desde varios hilos VMA se atasca en su candado; con la memoria reservada cuesta ~0,5 ms).
  uint64_t prepare_total = 0;
  for (Job& j : jobs) {
    if (!REXCVAR_GET(ac6_vk_texture_prepare) || !CanPrepareTexture(j.f, j.dim, j.shape)) continue;
    bool hd_pending = false;
    if (j.dim == 0 && j.shape.layers == 1 && glyphs::IsGlyph(j.pre.hash)) continue;  // icono: lo hace GetTexture
    if (j.dim == 0 && j.shape.layers == 1 && remaster::FindDynamic(j.pre.hash)) continue;  // HD del port: GetTexture
    if (j.dim == 0 && j.shape.layers == 1 && remaster::Active() &&
        (remaster::Find(j.pre.hash, j.shape.width, j.shape.height, uint32_t(j.f.mip_max_level) + 1, uint32_t(j.f.format),
                        &hd_pending) || hd_pending))
      continue;  // tiene versión HD (o se está leyendo): la sube GetTexture
    const uint64_t bytes = LevelOffsets(j.shape, *j.info, j.shape.width, j.shape.height, j.offsets);
    const auto [chunk, at] = AllocStaging(r, bytes);
    if (!chunk) continue;
    if (!CreateGuestImage(r, j.f, j.dim, j.shape, j.format, j.shape.width, j.shape.height, j.pre.texture, j.pre.view)) {
      j.pre.view.reset();
      j.pre.texture.reset();
      continue;
    }
    j.map = chunk->map + at;
    j.pre.staging = chunk->buffer.get();
    j.pre.staging_at = at;
    j.pre.staging_bytes = bytes;
    j.pre.staging_frame = r.frame_number;
    prepare_total += bytes;
  }
  // 3) Niveles sin tiling directamente en la memoria de subida, en paralelo.
  if (prepare_total)
    ParallelBands(uint32_t(jobs.size()), 1, prepare_total, [&](uint32_t a, uint32_t b) {
      for (uint32_t i = a; i < b; ++i) {
        Job& j = jobs[i];
        if (!j.map) continue;
        for (uint32_t l = 0; l < j.shape.levels; ++l)
          if (l || j.pre.base_size) UntileLevel(j.f, j.shape, j.dim, l, *j.info, j.map + j.offsets[l]);
      }
    });
  for (Job& j : jobs) r.tex_prehash.emplace(j.key, std::move(j.pre));
  r.tex_prehashed += jobs.size();
}
// Paso 13: índices de textura y sampler de las ranuras que usan el VS y el PS del draw.
void PrepareTextures(Renderer& r) {
  r.draw_tex.fill(0);
  if (!r.sets[0]) return;
  for (const uint32_t object : {r.state[kStateVertexShader], r.state[kStatePixelShader]}) {
    const auto* sh = FindShader(r, object);
    if (!sh || !sh->ok) continue;
    for (const shaders::TextureUse& u : sh->textures) {
      if (u.slot >= 32 || u.dimension == 0) continue;  // 1D: no aparece en AC6
      const uint32_t dim = u.dimension - 1;  // 2D 0, 3D 1, cubo 2
      rex::graphics::xenos::xe_gpu_texture_fetch_t f;
      std::memcpy(&f, &r.state[kStateFetch + 6 * u.slot], sizeof(f));
      r.draw_tex[dim * 32 + u.slot] = GetTexture(r, f, dim);
      const bool scaled = r.tex_scaled && Scale() > 1.0;
      r.draw_tex[3 * 32 + u.slot] = GetSampler(r, f);
      {
        // Signos (0 sin signo, 1 con signo, 2 desplazado, 3 gamma) tras el swizzle, y exponente.
        const uint32_t sw = (f.dword_3 >> 1) & 0xFFF, signs = (f.dword_0 >> 2) & 0xFF;
        uint32_t info = ((f.dword_3 >> 13) & 63) << 8;
        if (scaled) info |= 0x4000;
        for (uint32_t k = 0; k < 4; ++k) {
          const uint32_t comp = (sw >> (3 * k)) & 7;
          if (comp < 4) info |= ((signs >> (2 * comp)) & 3) << (2 * k);
        }
        if (r.texture_info[u.slot] != info) {
          r.texture_info[u.slot] = info;
          r.shared_dirty = true;
        }
      }
      ++r.tex_binds;
    }
  }
  if (r.draw_tex != r.last_tex) r.shared_dirty = true;
}

}  // namespace ac6::vk::detail
