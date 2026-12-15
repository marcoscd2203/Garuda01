// Renderer Vulkan propio: superficies del juego (imágenes por D3DSurface, copias de EDRAM entre superficies, borrados,
// cuadros, volcados), pasadas de profundidad y gamma, y resolves. Tipos y estado compartido en ac6_vk_internal.h. Código propio.
#include "ac6_vk_internal.h"

#include <plume_vulkan.h>
#include <rex/graphics/ac6_reflex.h>

REXCVAR_DECLARE(double, ac6_fps_target);

namespace ac6::vk::detail {

plume::RenderFormat ColorFormat(uint32_t f) {
  using F = plume::RenderFormat;
  switch (f) {
    case 0:  // 8_8_8_8
    case 1:  // 8_8_8_8_GAMMA
      return F::R8G8B8A8_UNORM;
    case 2:   // 2_10_10_10
    case 10:  // 2_10_10_10_AS_10_10_10_10
      return F::R10G10B10A2_UNORM;
    case 3:   // 2_10_10_10_FLOAT
    case 12:  // 2_10_10_10_FLOAT_AS_16_16_16_16
    case 7:   // 16_16_16_16_FLOAT
      return F::R16G16B16A16_FLOAT;
    case 4: return F::R16G16_SNORM;
    case 5: return F::R16G16B16A16_SNORM;
    case 6: return F::R16G16_FLOAT;
    case 14: return F::R32_FLOAT;
    case 15: return F::R32G32_FLOAT;
    default: return F::R8G8B8A8_UNORM;
  }
}

bool Is64bpp(const SurfKey& k) { return !k.depth && (k.format == 5 || k.format == 7 || k.format == 15); }

// Altura de la salida: la forzada en pruebas, el monitor en pantalla completa o la ventana.
int OutputHeight() {
  unsigned w = 0, h = 0;
  if (std::sscanf(REXCVAR_GET(ac6_fsr3_output).c_str(), "%ux%u", &w, &h) == 2 && h) return int(h);
  const int window = REXCVAR_GET(window_height);
#if defined(_WIN32)
  if (REXCVAR_GET(fullscreen) || window <= 0) {
    DEVMODEW mode{};
    mode.dmSize = sizeof(mode);
    if (EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &mode) && mode.dmPelsHeight)
      return int(mode.dmPelsHeight);
  }
#endif
  return window > 0 ? window : 1080;
}

// Fija durante la ejecución: las imágenes se crean a esta escala.
double Scale() {
  static const double scale = [] {
    const std::string q = REXCVAR_GET(ac6_upscale_quality), effect = REXCVAR_GET(present_effect);
    double s = 0.0;
    if (effect == "fsr" || effect == "fsr2" || effect == "fsr3" || effect == "dlss" ||
        effect == "xess" || effect == "nis") {
      const double ratio = q == "native" ? 1.0 : q == "quality" ? 1.5 : q == "balanced" ? 1.7
                         : q == "performance" ? 2.0 : q == "ultra" ? 3.0 : 0.0;
      if (ratio > 0.0) s = OutputHeight() / 720.0 / ratio;
    }
    if (s <= 0.0) s = REXCVAR_GET(ac6_vk_scale);
    if (s <= 0.0) s = std::max(1.0, double(REXCVAR_GET(draw_resolution_scale_x)));
    s = std::clamp(s, 0.5, 8.0);
    s = std::lround(s * 720.0 / 2.0) * 2 / 720.0;  // altura par
    REXLOG_INFO("AC6 VK: escala {:.3f} ({}x{})", s, std::lround(1280 * s), std::lround(720 * s));
    return s;
  }();
  return scale;
}

void Transition(Renderer& r, Image& img, plume::RenderTextureLayout layout) {
  if (img.layout == layout) return;
  plume::RenderTextureBarrier b(img.texture.get(), layout);
  r.List().barriers(plume::RenderBarrierStage::GRAPHICS | plume::RenderBarrierStage::COPY, nullptr,
                    0, &b, 1);
  img.layout = layout;
}

// Imagen de una superficie; la crea la primera vez.
Image* GetImage(Renderer& r, const SurfKey& k) {
  if (r.images.size() >= kMaxImages || !k.pitch || !k.height) {
    if (!r.image_limit_logged) {
      r.image_limit_logged = true;
      REXLOG_WARN("AC6 VK: superficie sin imagen ({}): límite o tamaño nulo", Describe(k));
    }
    return nullptr;
  }
  const double scale = Scale();
  auto img = std::make_unique<Image>();
  img->key = k;
  img->index = uint32_t(r.images.size());
  img->width = std::max(1u, uint32_t(std::lround(k.pitch * scale)));
  img->height = std::max(1u, uint32_t(std::lround(k.height * scale)));
  const uint32_t sx = k.samples >= 2 ? 2 : 1, sy = k.samples >= 1 ? 2 : 1;
  img->tiles = std::min<uint32_t>(((k.pitch * sx * (Is64bpp(k) ? 2 : 1) + 79) / 80) *
                                      ((k.height * sy + 15) / 16),
                                  kEdramTiles);
  const plume::RenderFormat format = k.depth
                                         ? (k.format ? plume::RenderFormat::D32_FLOAT_S8_UINT : r.d24s8)
                                         : ColorFormat(k.format);
  const plume::RenderMultisampling ms(plume::RenderSampleCounts(1u << k.samples));
  const auto created0 = std::chrono::steady_clock::now();
  img->texture = CreateTargetTexture(r,
      k.depth ? plume::RenderTextureDesc::DepthTarget(img->width, img->height, format, ms)
              : plume::RenderTextureDesc::ColorTarget(img->width, img->height, format, ms));
  if (img->texture) {
    const plume::RenderTexture* tex = img->texture.get();
    img->framebuffer = r.device->createFramebuffer(
        k.depth ? plume::RenderFramebufferDesc(nullptr, 0, tex)
                : plume::RenderFramebufferDesc(&tex, 1));
  }
  if (!img->texture || !img->framebuffer) {
    REXLOG_ERROR("AC6 VK: no se pudo crear la imagen de {} ({}x{})", Describe(k), img->width,
                 img->height);
    r.index.emplace(k, ~0u);  // no volver a intentarlo
    return nullptr;
  }
  img->texture->setName(Describe(k));
  img->format = format;
  const uint64_t bytes = uint64_t(img->width) * img->height * (1u << k.samples) *
                         plume::RenderFormatSize(format);
  r.image_bytes += bytes;
  REXLOG_INFO("AC6 VK: imagen {} -> {}x{} formato {} ({} KB)", Describe(k), img->width,
              img->height, int(format), bytes / 1024);
  if (const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - created0).count(); ms > 5.0)
    REXLOG_WARN("AC6 VK: imagen {} ({}x{}, {} KB) creada en {:.1f} ms", Describe(k), img->width, img->height, bytes / 1024, ms);
  r.index.emplace(k, img->index);
  r.images.push_back(std::move(img));
  return r.images.back().get();
}

Image* Lookup(Renderer& r, const SurfKey& k) {
  auto it = r.index.find(k);
  if (it != r.index.end()) return it->second == ~0u ? nullptr : r.images[it->second].get();
  return GetImage(r, k);
}
void CopySurface(Renderer& r, Image& dst, Image& src, const std::vector<uint32_t>& tiles) {
  // Origen recién borrado y sin dibujar que cubre todo el destino: basta con borrarlo igual.
  if (src.pending_clear && tiles.size() >= dst.tiles && dst.key.depth == src.key.depth &&
      dst.format == src.format && src.last_clear.rect_count == 0) {
    Cmd whole = src.last_clear;
    ClearImage(r, dst, whole, src.clear_depth, src.clear_stencil);
    dst.pending_clear = false;
    ++g_surface_clears;
    return;
  }
  if (r.hud.image == &dst && !r.hud.closed) r.hud.valid = false;  // la interfaz no se dibujó entera aquí
  if (TransferTiles(r, dst, src, tiles)) ++g_surface_copies;
  else ++g_surface_skipped;
}

// La superficie pasa a ser dueña de sus bloques; `sources` recibe los de otras superficies.
void TakeTiles(Renderer& r, Image& img, std::map<uint32_t, std::vector<uint32_t>>* sources) {
  for (uint32_t t = 0; t < img.tiles; ++t) {
    uint32_t& o = r.owner[(img.key.base + t) % kEdramTiles];
    if (o != img.index && o != ~0u && o < r.images.size()) {
      if (sources) (*sources)[o].push_back(t);
      if (r.images[o]) r.images[o]->owns_all = false;
    }
    o = img.index;
  }
  img.owns_all = true;
}
// Superficie ampliada del tiling con otra vista (alias) más reciente de la misma EDRAM: se trae.
void SyncAlias(Renderer& r, Image& img) {
  if (!r.tiling || r.alias_keys.empty()) return;
  SurfKey& latest = r.alias_latest[{img.key.base, img.key.depth}];
  if (latest.pitch && !(latest == img.key) && r.recording) {
    Image* src = Lookup(r, latest);
    if (src && src != &img && img.pending_clear) src->pending_clear = false;
    if (src && src != &img && !img.pending_clear) {
      std::vector<uint32_t> tiles(std::min(img.tiles, kEdramTiles));
      for (uint32_t t = 0; t < tiles.size(); ++t) tiles[t] = t;
      CopySurface(r, img, *src, tiles);
      src->pending_clear = false;  // a partir de aquí manda la otra vista
    }
  }
  latest = img.key;
}

void ModelWrite(Renderer& r, Image& img) {
  // La superficie del tiling a tamaño completo no cabe en la EDRAM: su contenido sale por los
  // Resolve, no por los bloques que comparte con otras.
  if (r.tiled_keys.count(img.key)) {
    SyncAlias(r, img);
    img.pending_clear = false;
    return;
  }
  // Atajo: ya es dueña de todos sus bloques (lo normal entre draws seguidos a la misma superficie).
  if (img.owns_all) {
    img.pending_clear = false;
    return;
  }
  std::map<uint32_t, std::vector<uint32_t>> sources;
  TakeTiles(r, img, &sources);
  if (img.pending_clear) r.copies_saved += sources.size();
  else r.copies += sources.size();
  if (!img.pending_clear && r.recording)
    for (const auto& [o, tiles] : sources)
      if (r.images[o]) CopySurface(r, img, *r.images[o], tiles);
  // Quien pierde bloques ya no puede contar con su borrado cuando los recupere.
  for (const auto& [o, tiles] : sources)
    if (r.images[o]) r.images[o]->pending_clear = false;
  img.pending_clear = false;
}

// Lectura de una superficie (resolve): trae lo que otras hayan escrito en sus bloques.
void ModelRead(Renderer& r, Image& img) {
  if (r.tiled_keys.count(img.key)) {
    const bool pending = img.pending_clear;
    img.pending_clear = false;
    SyncAlias(r, img);
    img.pending_clear = pending;
    return;
  }
  if (img.owns_all) return;
  const bool pending = img.pending_clear;
  img.pending_clear = false;
  ModelWrite(r, img);
  img.pending_clear = pending;
}

// Formato de EDRAM para las transferencias: 8888 (0), 2_10_10_10 (2), 16_16 float (6), 32 float
// (14), D24S8 (100), D24FS8 (101); ~0u sin soportar.
uint32_t TransferKind(const SurfKey& k) {
  if (k.depth) return 100 + (k.format & 1);
  switch (k.format) {
    case 0: case 1: return 0;
    case 2: case 10: return 2;
    case 3: case 12: return 3;
    case 4: return 4;
    case 6: return 6;
    case 14: return 14;
    case 5: return 5;
    case 7: return 7;
    case 15: return 15;
    default: return ~0u;
  }
}

std::string TransferHlsl(bool dms, bool sms, bool depth) {
  return fmt::format("#define DST_MS {}\n#define SRC_MS {}\n#define DST_DEPTH {}\n", int(dms),
                                               int(sms), int(depth)) + kTransferHlsl;
}
bool TransferTiles(Renderer& r, Image& dst, Image& src, const std::vector<uint32_t>& tiles) {
  if (PassTimes()) PassMark(r, "copia " + Describe(src.key) + " -> " + Describe(dst.key));
  auto& p = r.depth_pass;
  if (!PrepareDepthPass(r) || dst.index >= kMaxImages || src.index >= kMaxImages) return false;
  const uint32_t dk = TransferKind(dst.key), sk = TransferKind(src.key);
  const bool raw = dk == sk || (dst.key.depth && src.key.depth);
  auto packable = [](uint32_t k) { return k == 0 || k == 2 || k == 4 || k == 6 || k == 14 || k >= 100; };
  if (dk == ~0u || sk == ~0u || Is64bpp(dst.key) != Is64bpp(src.key) || (!raw && (!packable(dk) || !packable(sk)))) {
    static std::set<std::string> s_logged;
    if (s_logged.size() < 16 && s_logged.insert(Describe(dst.key) + "<-" + Describe(src.key)).second)
      REXLOG_WARN("AC6 VK transferencia de EDRAM sin hacer: {} <- {}", Describe(dst.key), Describe(src.key));
    return false;
  }
  if (!src.sampled_view) {
    src.sampled_view = src.texture->createTextureView(plume::RenderTextureViewDesc::Texture2D(src.format));
    if (!src.sampled_view) return false;
    p.set->setTexture(src.index, src.texture.get(), plume::RenderTextureLayout::SHADER_READ, src.sampled_view.get());
  }
  const bool dms = dst.key.samples != 0, sms = src.key.samples != 0;
  const uint64_t key = uint64_t(dst.format) | (uint64_t(dst.key.samples) << 16) | (uint64_t(sms) << 24) |
                       (uint64_t(dst.key.depth) << 25);
  auto& pipeline = r.transfer_pipelines[key];
  if (!pipeline) {
    auto& ps = r.transfer_shaders[(dms ? 1u : 0u) | (sms ? 2u : 0u) | (dst.key.depth ? 4u : 0u)];
    if (!ps) {
      std::vector<uint32_t> spirv;
      std::string errors;
      const std::string src_text = TransferHlsl(dms, sms, dst.key.depth);
      if (!shaders::CompileHlsl(src_text, true, spirv, errors)) {
        REXLOG_ERROR("AC6 VK transferencia: no compila el shader: {}", errors);
        return false;
      }
      ps = r.device->createShader(spirv.data(), spirv.size() * 4, "main", plume::RenderShaderFormat::SPIRV);
    }
    plume::RenderGraphicsPipelineDesc d;
    d.pipelineLayout = p.transfer_layout.get();
    d.vertexShader = p.vs.get();
    d.pixelShader = ps.get();
    d.primitiveTopology = plume::RenderPrimitiveTopology::TRIANGLE_LIST;
    d.cullMode = plume::RenderCullMode::NONE;
    d.multisampling = plume::RenderMultisampling(plume::RenderSampleCounts(1u << dst.key.samples));
    if (dst.key.depth) {
      d.depthTargetFormat = dst.format;
      d.depthEnabled = true;
      d.depthWriteEnabled = true;
      d.depthFunction = plume::RenderComparisonFunction::ALWAYS;
    } else {
      d.renderTargetCount = 1;
      d.renderTargetFormat[0] = dst.format;
      d.renderTargetBlend[0] = plume::RenderBlendDesc::Copy();
    }
    const auto t0 = std::chrono::steady_clock::now();
    pipeline = r.device->createGraphicsPipeline(d);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    if (ms > 5.0) REXLOG_WARN("AC6 VK transferencia: pipeline {} creado en {:.1f} ms", Describe(dst.key), ms);
    if (!pipeline) return false;
  }
  if (r.trace) TraceEvent(r, fmt::format("TRANSFERENCIA {} <- {} ({} de {} bloques)", Describe(dst.key), Describe(src.key), tiles.size(), dst.tiles));
  auto tile_pitch = [](const SurfKey& k) {
    return std::max(1u, (k.pitch * (k.samples >= 2 ? 2 : 1) * (Is64bpp(k) ? 2 : 1) + 79) / 80);
  };
  struct Push { uint32_t index, dp, sp; int32_t delta; uint32_t dms, sms, dk, sk; float scale; uint32_t direct; };
  const Push push{src.index, tile_pitch(dst.key), tile_pitch(src.key), int32_t(dst.key.base) - int32_t(src.key.base),
                  dst.key.samples, src.key.samples, raw ? dk : dk, raw ? dk : sk, float(Scale()),
                  dst.key.base == src.key.base && tile_pitch(dst.key) == tile_pitch(src.key) &&
                      (dk >= 100) == (sk >= 100) && Is64bpp(dst.key) == Is64bpp(src.key)};
  plume::RenderCommandList& list = r.List();
  Transition(r, src, plume::RenderTextureLayout::SHADER_READ);
  Transition(r, dst, dst.key.depth ? plume::RenderTextureLayout::DEPTH_WRITE : plume::RenderTextureLayout::COLOR_WRITE);
  list.setFramebuffer(dst.framebuffer.get());
  r.current_fb = dst.framebuffer.get();
  list.setViewports(plume::RenderViewport(0, 0, float(dst.width), float(dst.height)));
  r.current_viewport.fill(-1.0f);
  r.current_scissor.fill(-1);
  list.setPipeline(pipeline.get());
  r.current_pipeline = pipeline.get();
  list.setGraphicsPipelineLayout(p.transfer_layout.get());
  list.setGraphicsDescriptorSet(p.set.get(), 0);
  r.sets_bound = false;
  list.setGraphicsPushConstants(0, &push, 0, sizeof(push));
  // Un triángulo por tramo de bloques: filas completas seguidas, o trozos de fila.
  const uint32_t mx = dst.key.samples >= 2 ? 2 : 1, my = dst.key.samples >= 1 ? 2 : 1;
  const double tw = 80.0 / mx / (Is64bpp(dst.key) ? 2 : 1) * Scale(), th = 16.0 / my * Scale();
  auto draw = [&](uint32_t x0, uint32_t x1, uint32_t y0, uint32_t y1) {
    const plume::RenderRect rc(std::min(int32_t(std::lround(x0 * tw)), int32_t(dst.width)),
                               std::min(int32_t(std::lround(y0 * th)), int32_t(dst.height)),
                               std::min(int32_t(std::lround(x1 * tw)), int32_t(dst.width)),
                               std::min(int32_t(std::lround(y1 * th)), int32_t(dst.height)));
    if (rc.right <= rc.left || rc.bottom <= rc.top) return;
    list.setScissors(rc);
    list.drawInstanced(3, 1, 0, 0);
  };
  const uint32_t pitch = push.dp;
  size_t i = 0;
  while (i < tiles.size()) {
    size_t j = i + 1;
    while (j < tiles.size() && tiles[j] == tiles[j - 1] + 1) ++j;
    uint32_t a = tiles[i], b = tiles[j - 1] + 1;  // tramo [a, b)
    if (a % pitch) {
      const uint32_t e = std::min(b, (a / pitch + 1) * pitch);
      draw(a % pitch, a % pitch + (e - a), a / pitch, a / pitch + 1);
      a = e;
    }
    if (a < b && b / pitch > a / pitch) {
      draw(0, pitch, a / pitch, b / pitch);
      a = b / pitch * pitch;
    }
    if (a < b) draw(0, b - a, a / pitch, a / pitch + 1);
    i = j;
  }
  return true;
}

// Espera a que termine el envío de una ranura y anota su tiempo de GPU.
void PassMark(Renderer& r, const std::string& name) {
  FrameSlot& s = r.slots[r.slot];
  if (s.pass_names.size() + 2 >= kPassQueries || (!s.pass_names.empty() && s.pass_names.back() == name)) return;
  s.list->writeTimestamp(s.queries.get(), uint32_t(2 + s.pass_names.size()));
  s.pass_names.push_back(name);
}
bool PassTimes() {
  static const bool on = REXCVAR_GET(ac6_vk_pass_times);
  return on;
}

void Retire(Renderer& r, FrameSlot& s) {
  if (!s.submitted) return;
  const auto wait0 = std::chrono::steady_clock::now();
  r.queue->waitForCommandFence(s.fence.get());  // también la reinicia
  g_gpu_wait_us += std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - wait0).count();
  r.wait_us += std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - wait0).count();
  if (const int32_t error = debug::DeviceError(); error && !r.lost) {
    r.lost = true;
    REXLOG_ERROR("AC6 VK: error {} del dispositivo (¿perdido?); el renderer propio se detiene. {}",
                 error, r.crumbs.Report());
  }
  if (!s.lum_base.empty() && s.lum) {
    static FILE* f = std::fopen(REXCVAR_GET(ac6_vk_exposure_log).c_str(), "w");
    if (const auto* v = static_cast<const float*>(s.lum->map())) {
      if (f) {
        std::fprintf(f, "%.3f", std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count());
        for (size_t i = 0; i < s.lum_base.size(); ++i) std::fprintf(f, ",%08X=%g", s.lum_base[i], v[64 * i]);
        std::fputc(10, f);
        std::fflush(f);
      }
      s.lum->unmap();
    }
    s.lum_base.clear();
  }
  s.queries->queryResults();
  const uint64_t* ts = s.queries->getResults();  // en nanosegundos
  if (!s.pass_names.empty()) {
    ++r.pass_frames;
    for (size_t i = 0; i < s.pass_names.size(); ++i) {
      const uint64_t a = ts[2 + i], b = i + 1 < s.pass_names.size() ? ts[3 + i] : ts[1];
      auto& p = r.pass_times[s.pass_names[i]];
      if (b > a) p.first += double(b - a) * 1e-6;
      ++p.second;
    }
    s.pass_names.clear();
  }
  if (ts[1] >= ts[0]) {
    const double ms = double(ts[1] - ts[0]) * 1e-6;
    r.gpu_ms_sum += ms;
    r.gpu_ms_max = std::max(r.gpu_ms_max, ms);
    ++r.gpu_samples;
    g_session_gpu_us.fetch_add(uint64_t(ms * 1000.0), std::memory_order_relaxed);
    g_session_gpu_samples.fetch_add(1, std::memory_order_relaxed);
    // ¿La GPU va al límite? Media móvil del tiempo de GPU frente al intervalo del objetivo de FPS, con
    // histéresis (entra por encima del 75 %, sale por debajo del 55 %). Decide el boost de Reflex.
    static double ema = 0.0;
    ema = ema == 0.0 ? ms : ema + (ms - ema) * 0.05;
    const double target = REXCVAR_GET(ac6_fps_target);
    const double interval = 1000.0 / (target > 1.0 ? target : 60.0);
    namespace ar = rex::graphics::ac6reflex;
    const bool bound = ar::gpu_bound.load(std::memory_order_relaxed);
    if (!bound && ema > interval * 0.75) ar::gpu_bound.store(true, std::memory_order_relaxed);
    else if (bound && ema < interval * 0.55) ar::gpu_bound.store(false, std::memory_order_relaxed);
  }
  s.submitted = false;
}

void WaitIdle(Renderer& r) {
  for (FrameSlot& s : r.slots) Retire(r, s);
}

// Paso 17: escribe un volcado ya leído de la GPU como BMP de 24 bits (a lo sumo 960 de ancho, como
// las capturas del motor actual).
void WriteDump(Renderer::Dump& d) {
  const auto* data = static_cast<const uint8_t*>(d.buffer->map());
  if (!data) return;
  uint32_t step = 1;
  while (d.width / step > 960) ++step;
  const uint32_t w = d.width / step, h = d.height / step, row = (w * 3 + 3) & ~3u;
  std::vector<uint8_t> out(54 + size_t(row) * h, 0);
  auto put32 = [&](size_t o, uint32_t v) {
    for (int i = 0; i < 4; ++i) out[o + i] = uint8_t(v >> (8 * i));
  };
  out[0] = 'B';
  out[1] = 'M';
  put32(2, uint32_t(out.size()));
  put32(10, 54);
  put32(14, 40);
  put32(18, w);
  put32(22, h);
  out[26] = 1;
  out[28] = 24;
  for (uint32_t y = 0; y < h; ++y) {
    uint8_t* dst = out.data() + 54 + size_t(h - 1 - y) * row;
    for (uint32_t x = 0; x < w; ++x) {
      const uint8_t* p = data + size_t(y * step) * d.row + size_t(x * step) * (d.row / d.width);
      float rgb[3];
      if (d.format == plume::RenderFormat::R10G10B10A2_UNORM) {
        uint32_t v;
        std::memcpy(&v, p, 4);
        for (int c = 0; c < 3; ++c) rgb[c] = float((v >> (10 * c)) & 0x3FF) / 1023.0f;
      } else if (d.format == plume::RenderFormat::R16G16B16A16_FLOAT) {
        for (int c = 0; c < 3; ++c) {
          uint16_t hv;
          std::memcpy(&hv, p + 2 * c, 2);
          rgb[c] = std::clamp(float(std::bit_cast<_Float16>(hv)), 0.0f, 1.0f);
        }
      } else if (d.format == plume::RenderFormat::B8G8R8A8_UNORM) {
        for (int c = 0; c < 3; ++c) rgb[c] = p[2 - c] / 255.0f;
      } else {
        for (int c = 0; c < 3; ++c) rgb[c] = p[c] / 255.0f;
      }
      for (int c = 0; c < 3; ++c) dst[x * 3 + 2 - c] = uint8_t(std::lround(std::clamp(rgb[c], 0.0f, 1.0f) * 255.0f));
    }
  }
  d.buffer->unmap();
  std::error_code ec;
  const std::filesystem::path path = std::filesystem::u8path(d.name);
  std::filesystem::create_directories(path.parent_path(), ec);
  if (FILE* f = _wfopen(path.c_str(), L"wb")) {
    std::fwrite(out.data(), 1, out.size(), f);
    std::fclose(f);
  }
}

void TraceFlush(Renderer& r) {
  if (!r.trace || (!r.trace_draws && !r.trace_skipped)) return;
  r.trace_log += fmt::format("  {} draws ({} sin hacer) en {}\n", r.trace_draws, r.trace_skipped, r.trace_target);
  r.trace_draws = r.trace_skipped = 0;
}
void TraceEvent(Renderer& r, const std::string& what) {
  if (!r.trace) return;
  TraceFlush(r);
  r.trace_log += "  " + what + "\n";
}
std::string BoundText(const Cmd& c) {
  std::string t;
  for (uint32_t i = 0; i < 5; ++i)
    if ((c.mask >> i) & 1) t += (t.empty() ? "" : " + ") + Describe(c.keys[i]);
  return t.empty() ? "nada" : t;
}

// Paso 17: lectura de vuelta de un destino de Resolve a un .bmp (se escribe al salir su cuadro).
void DumpResolved(Renderer& r, const Renderer::Resolved& res, const std::string& path) {
  const uint32_t bpp = plume::RenderFormatSize(res.format);
  if ((bpp != 4 && bpp != 8) || !res.texture) return;
  Renderer::Dump d;
  d.width = res.width;
  d.height = res.height;
  d.row = res.width * bpp;
  d.format = res.format;
  d.frame = r.frame_number;
  d.buffer = r.device->createBuffer(plume::RenderBufferDesc::ReadbackBuffer(uint64_t(d.row) * d.height));
  if (!d.buffer) return;
  d.name = path;
  plume::RenderCommandList& list = r.List();
  list.barriers(plume::RenderBarrierStage::COPY,
                plume::RenderTextureBarrier(res.texture.get(), plume::RenderTextureLayout::COPY_SOURCE));
  list.copyTextureRegion(plume::RenderTextureCopyLocation::PlacedFootprint(d.buffer.get(), res.format, d.width,
                                                                          d.height, 1, d.width),
                         plume::RenderTextureCopyLocation::Subresource(res.texture.get()));
  list.barriers(plume::RenderBarrierStage::GRAPHICS,
                plume::RenderTextureBarrier(res.texture.get(), plume::RenderTextureLayout::SHADER_READ));
  r.dumps.push_back(std::move(d));
}

// Depuración: lectura de vuelta de una imagen de superficie (sin MSAA) en su estado actual.
void DumpImage(Renderer& r, Image& img, const std::string& path) {
  const uint32_t bpp = plume::RenderFormatSize(img.format);
  if ((bpp != 4 && bpp != 8) || !img.texture || img.key.samples) return;
  Renderer::Dump d;
  d.width = img.width;
  d.height = img.height;
  d.row = img.width * bpp;
  d.format = img.format;
  d.frame = r.frame_number;
  d.buffer = r.device->createBuffer(plume::RenderBufferDesc::ReadbackBuffer(uint64_t(d.row) * d.height));
  if (!d.buffer) return;
  d.name = path;
  const auto before = img.layout;
  Transition(r, img, plume::RenderTextureLayout::COPY_SOURCE);
  r.List().copyTextureRegion(plume::RenderTextureCopyLocation::PlacedFootprint(d.buffer.get(), img.format, d.width,
                                                                              d.height, 1, d.width),
                             plume::RenderTextureCopyLocation::Subresource(img.texture.get()));
  Transition(r, img, before);
  r.dumps.push_back(std::move(d));
}

// Paso 17: en el Swap, pide la lectura de la imagen presentada (la copia del Resolve del front
// buffer) cada ac6_vk_dump_seconds.
void RequestDump(Renderer& r, const Cmd& c) {
  const double every = REXCVAR_GET(ac6_vk_dump_seconds);
  const std::string dir = REXCVAR_GET(ac6_screenshot_dir);
  if (every <= 0 || dir.empty() || !c.a || !g_memory || !r.recording) return;
  static bool dir_made = false;  // con ac6_screenshot_seconds = 0 nadie más crea la carpeta
  if (!dir_made) {
    dir_made = true;
    std::error_code ec;
    std::filesystem::create_directories(std::filesystem::u8path(dir), ec);
  }
  const double t = ac6::autotest::GameSeconds();
  if (t < 0 || t - r.last_dump < every) return;
  uint32_t words[6];
  for (uint32_t i = 0; i < 6; ++i)
    words[i] = c.fetch[i];
  rex::graphics::xenos::xe_gpu_texture_fetch_t f;
  std::memcpy(&f, words, sizeof(f));
  const auto it = r.resolved.find((uint32_t(f.base_address) << 12) & 0x1FFFFFFFu);
  if (it == r.resolved.end() || !it->second.texture) return;
  const auto& res = it->second;
  const uint32_t bpp = plume::RenderFormatSize(res.format);
  if (bpp != 4 && bpp != 8) return;
  r.last_dump = t;
  const double trace_at = REXCVAR_GET(ac6_vk_trace_at);
  if (!r.trace_done && (ac6::autotest::FlyingForCaptures() && t > (trace_at > 0 ? trace_at : 120.0))) {
    r.trace = true;  // el cuadro siguiente
    r.trace_done = true;
    r.trace_log.clear();
    r.trace_dir = dir;
    r.trace_seq = 0;
    // Con la traza, también todos los destinos de Resolve (cadena de posproceso entera).
    for (const auto& [address, other] : r.resolved) {
      char n[64];
      std::snprintf(n, sizeof(n), "vk-res-%08X-%ux%u.bmp", address, other.width, other.height);
      const auto u8 = (std::filesystem::u8path(dir) / n).u8string();
      DumpResolved(r, other, std::string(u8.begin(), u8.end()));
    }
  }
  Renderer::Dump d;
  d.width = res.width;
  d.height = res.height;
  d.row = res.width * bpp;
  d.format = res.format;
  d.frame = r.frame_number;
  d.buffer = r.device->createBuffer(plume::RenderBufferDesc::ReadbackBuffer(uint64_t(d.row) * d.height));
  if (!d.buffer) return;
  char name[64];
  std::snprintf(name, sizeof(name), "vk-t%05.0fs%s.bmp", t, ac6::autotest::FlyingForCaptures() ? "-vuelo" : "");
  {
    const auto u8 = (std::filesystem::u8path(dir) / name).u8string();
    d.name.assign(u8.begin(), u8.end());
  }
  plume::RenderCommandList& list = r.List();
  list.barriers(plume::RenderBarrierStage::COPY,
                plume::RenderTextureBarrier(res.texture.get(), plume::RenderTextureLayout::COPY_SOURCE));
  list.copyTextureRegion(plume::RenderTextureCopyLocation::PlacedFootprint(d.buffer.get(), res.format, d.width,
                                                                          d.height, 1, d.width),
                         plume::RenderTextureCopyLocation::Subresource(res.texture.get()));
  list.barriers(plume::RenderBarrierStage::GRAPHICS,
                plume::RenderTextureBarrier(res.texture.get(), plume::RenderTextureLayout::SHADER_READ));
  r.dumps.push_back(std::move(d));
}

void BeginFrame(Renderer& r) {
  FrameSlot& s = r.slots[r.slot];
  Retire(r, s);
  s.list->begin();
  debug::BeginLabel(s.list.get(), fmt::format("AC6 cuadro {}", r.frame_number), 0x3070C0);
  r.crumbs.BeginSlot(r.slot, r.frame_number);
  r.crumbs.Begin(s.list.get(), r.slot, "cuadro");
  s.list->resetQueryPool(s.queries.get(), 0, PassTimes() ? kPassQueries : 2);
  s.pass_names.clear();
  if (!r.dummies_ready && r.dummy[0]) {
    r.dummies_ready = true;
    for (auto& d : r.dummy)
      if (d) s.list->barriers(plume::RenderBarrierStage::GRAPHICS,
                              plume::RenderTextureBarrier(d.get(), plume::RenderTextureLayout::SHADER_READ));
  }
  s.list->writeTimestamp(s.queries.get(), 0);
  s.consts_used = 0;
  s.indices_used = 0;
  s.vertices_used = 0;
  r.draw_consts = DrawConstants{};
  r.current_fb = nullptr;
  r.current_pipeline = nullptr;
  r.sets_bound = false;
  r.current_ib = nullptr;
  r.current_viewport.fill(-1.0f);
  r.current_scissor.fill(-1);
  // Trozos de subida sin uso en 10 s (la carga de una misión pide muchos): fuera, uno por cuadro.
  for (size_t i = 0; i < r.staging.size(); ++i)
    if (r.staging[i].frame + 600 < r.frame_number) {
      g_trash.Add({std::move(r.staging[i].buffer)});
      r.staging.erase(r.staging.begin() + i);
      break;
    }
  const auto retire0 = std::chrono::steady_clock::now();
  for (auto it = r.resolve_alternates.begin(); it != r.resolve_alternates.end();) {
    if (it->second.used_frame + 60 > r.frame_number) {
      ++it;
    } else {
      RetireResolved(r, it->second);
      it = r.resolve_alternates.erase(it);
    }
  }
  // Búferes retirados cuyo cuadro ya terminó (Retire acaba de esperar a esta ranura).
  std::erase_if(r.retired, [&](RetiredBuffer& b) {
    if (b.frame + kFrameSlots > r.frame_number) return false;
    g_trash.Add({std::move(b.buffer)});
    return true;
  });
  std::erase_if(r.retired_framebuffers, [&](const auto& f) { return f.second + kFrameSlots <= r.frame_number; });
  std::erase_if(r.dumps, [&](Renderer::Dump& d) {
    if (d.frame + kFrameSlots > r.frame_number) return false;
    WriteDump(d);
    return true;
  });
  std::erase_if(r.retired_textures, [&](RetiredTexture& t) {
    if (t.frame + kFrameSlots > r.frame_number) return false;
    if (t.descriptor) r.free_descriptors[t.dim].push_back(t.descriptor);
    g_trash.Add({nullptr, std::move(t.texture), std::move(t.view)});
    return true;
  });
  r.retire_us += std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - retire0).count();
  r.alu_dirty = r.shared_dirty = true;  // el anillo es por cuadro: el primer draw sube todo
  r.recording = true;
}

void EndFrame(Renderer& r) {
  FrameSlot& s = r.slots[r.slot];
  s.list->setFramebuffer(nullptr);
  if (PassTimes())
    for (uint32_t i = uint32_t(2 + s.pass_names.size()); i < kPassQueries; ++i) s.list->writeTimestamp(s.queries.get(), i);
  s.list->writeTimestamp(s.queries.get(), 1);
  r.crumbs.End(s.list.get(), r.slot);
  debug::EndLabel(s.list.get());
  s.list->end();
  r.copier.Wait();  // vértices del cuadro copiados antes de que la GPU los lea
  const plume::RenderCommandList* lists[] = {s.list.get()};
  r.queue->executeCommandLists(lists, 1, nullptr, 0, nullptr, 0, s.fence.get());
  s.submitted = true;
  if (r.present_frame) present::Submitted(r.queue.get(), r.present_copied);
  r.present_frame = r.present_copied = false;
  r.recording = false;
  r.slot = (r.slot + 1) % kFrameSlots;
  ++r.frames;
  r.checker.Frame([&](const Checker::Job& j) {
    if (j.vertices) {
      if (const auto it = r.vertex_buffers.find(j.key); it != r.vertex_buffers.end()) it->second.recheck = true;
    } else if (const auto it = r.textures.find(j.key); it != r.textures.end()) {
      it->second.recheck = true;
    }
  });
  ++r.frame_number;
}

void ClearImage(Renderer& r, Image& img, const Cmd& c, bool clear_depth, bool clear_stencil) {
  if (&img == r.hud.image && r.hud.closed) r.hud.cleared = true;
  // Rectángulos del juego (en píxeles de la superficie) a la escala de la imagen.
  std::array<plume::RenderRect, kMaxClearRects> rects;
  uint32_t n = 0;
  const double scale = Scale();
  auto sx = [&](int32_t v) {
    return std::clamp<int32_t>(int32_t(std::lround(v * scale)), 0, int32_t(img.width));
  };
  auto sy = [&](int32_t v) {
    return std::clamp<int32_t>(int32_t(std::lround(v * scale)), 0, int32_t(img.height));
  };
  for (uint32_t i = 0; i < c.rect_count && i < kMaxClearRects; ++i) {
    const plume::RenderRect rc(sx(c.rects[i][0]), sy(c.rects[i][1]), sx(c.rects[i][2]),
                               sy(c.rects[i][3]));
    if (rc.right > rc.left && rc.bottom > rc.top) rects[n++] = rc;
  }
  if (c.rect_count && !n) return;  // todos los rectángulos vacíos
  if (r.hud.image == &img) r.hud.valid = false;
  const auto model0 = std::chrono::steady_clock::now();
  if (n) ModelWrite(r, img);  // parcial: lo demás sigue siendo lo que había
  else if (!r.tiled_keys.count(img.key)) TakeTiles(r, img, nullptr);
  else if (r.tiling) r.alias_latest[{img.key.base, img.key.depth}] = img.key;
  const auto list0 = std::chrono::steady_clock::now();
  plume::RenderCommandList& list = r.List();
  Transition(r, img, img.key.depth ? plume::RenderTextureLayout::DEPTH_WRITE
                                   : plume::RenderTextureLayout::COLOR_WRITE);
  if (const auto now = std::chrono::steady_clock::now(); now - model0 > std::chrono::milliseconds(10))
    REXLOG_WARN("AC6 VK borrado lento de {}: modelo de la EDRAM {:.1f} ms, lista y transición {:.1f} ms", Describe(img.key),
                std::chrono::duration<double, std::milli>(list0 - model0).count(),
                std::chrono::duration<double, std::milli>(now - list0).count());
  list.setFramebuffer(img.framebuffer.get());
  r.current_fb = img.framebuffer.get();
  if (r.crumbs.enabled()) r.crumbs.Begin(&list, r.slot, "borrado " + Describe(img.key));
  if (img.key.depth) {
    list.clearDepthStencil(clear_depth, clear_stencil, std::clamp(c.z, 0.0f, 1.0f),
                           c.stencil & 0xFF, n ? rects.data() : nullptr, n);
    ++r.depth_clears;
  } else {
    const plume::RenderColor v =
        c.float_color ? plume::RenderColor(c.fcolor[0], c.fcolor[1], c.fcolor[2], c.fcolor[3])
                      : plume::RenderColor(float((c.color >> 16) & 0xFF) / 255.0f,
                                           float((c.color >> 8) & 0xFF) / 255.0f,
                                           float(c.color & 0xFF) / 255.0f,
                                           float(c.color >> 24) / 255.0f);
    list.clearColor(0, v, n ? rects.data() : nullptr, n);
    ++r.color_clears;
  }
  r.crumbs.End(&list, r.slot);
  if (c.rect_count) {
    ++r.rect_clears;
  } else {
    img.pending_clear = true;  // un borrado parcial no evita traer el resto
    img.last_clear = c;
    img.clear_depth = clear_depth;
    img.clear_stencil = clear_stencil;
    // Superficie del tiling a tamaño completo: no está en el modelo de la EDRAM, pero en la consola
    // el borrado sí queda en sus bloques. Se anota en la superficie original del tiling, que pasa a
    // ser dueña de sus bloques, para que lo hereden las que se dibujen después encima.
    if (r.tiled_keys.count(img.key)) {
      for (uint32_t i = 0; i < 5; ++i) {
        if (!((r.tile_mask >> i) & 1) || r.tile_keys[i].depth != img.key.depth) continue;
        if (r.tile_keys[i] == img.key || r.tiled_keys.count(r.tile_keys[i])) continue;
        SurfKey e = r.tile_keys[i];
        e.pitch = std::max(e.pitch, r.tile_width);
        e.height = std::max(e.height, r.tile_height);
        if (!(e == img.key)) continue;
        Image* orig = Lookup(r, r.tile_keys[i]);
        if (!orig) continue;
        for (uint32_t t = 0; t < orig->tiles; ++t) {
          uint32_t& o = r.owner[(orig->key.base + t) % kEdramTiles];
          if (o != orig->index && o != ~0u && o < r.images.size() && r.images[o]) r.images[o]->owns_all = false;
          o = orig->index;
        }
        orig->owns_all = true;
        Cmd whole = c;
        whole.rect_count = 0;
        ClearImage(r, *orig, whole, clear_depth, clear_stencil);  // no está en el tiling: no vuelve aquí
      }
    }
  }
}

// Pase del resolve de profundidad (se prepara la primera vez que hace falta).
bool PrepareDepthPass(Renderer& r) {
  auto& p = r.depth_pass;
  if (p.tried) return p.ok;
  p.tried = true;
  static const char* kVs =
      "float4 main(uint id : SV_VertexID) : SV_Position {\n"
      "  float2 t = float2((id << 1) & 2, id & 2);\n"
      "  return float4(t * 2.0 - 1.0, 0.0, 1.0);\n"
      "}\n";
  static const char* kPs[2] = {
      "[[vk::binding(0, 0)]] Texture2D<float> g_Depth[] : register(t0, space0);\n"
      "struct P { uint index; int x; int y; }; [[vk::push_constant]] P g_P;\n"
      "float main(float4 pos : SV_Position) : SV_Target {\n"
      "  return g_Depth[g_P.index].Load(int3(int2(pos.xy) + int2(g_P.x, g_P.y), 0));\n"
      "}\n",
      "[[vk::binding(0, 0)]] Texture2DMS<float> g_Depth[] : register(t0, space0);\n"
      "struct P { uint index; int x; int y; }; [[vk::push_constant]] P g_P;\n"
      "float main(float4 pos : SV_Position) : SV_Target {\n"
      "  return g_Depth[g_P.index].Load(int2(pos.xy) + int2(g_P.x, g_P.y), 0);\n"
      "}\n"};
  std::vector<uint32_t> spirv;
  std::string errors;
  auto make = [&](const char* src, bool pixel) -> std::unique_ptr<plume::RenderShader> {
    spirv.clear();
    if (!shaders::CompileHlsl(src, pixel, spirv, errors)) {
      REXLOG_ERROR("AC6 VK resolve de profundidad: no compila el shader: {}", errors);
      return nullptr;
    }
    return r.device->createShader(spirv.data(), spirv.size() * 4, "main", plume::RenderShaderFormat::SPIRV);
  };
  p.vs = make(kVs, false);
  p.ps[0] = make(kPs[0], true);
  p.ps[1] = make(kPs[1], true);
  if (!p.vs || !p.ps[0] || !p.ps[1]) return false;
  const plume::RenderDescriptorRange range(plume::RenderDescriptorRangeType::TEXTURE, 0, kMaxImages);
  const plume::RenderDescriptorSetDesc set_desc(&range, 1, true, kMaxImages);
  p.set = r.device->createDescriptorSet(set_desc);
  const plume::RenderPushConstantRange push(0, 0, 0, 12, plume::RenderShaderStageFlag::PIXEL);
  p.layout = r.device->createPipelineLayout(plume::RenderPipelineLayoutDesc(&push, 1, &set_desc, 1, false, true));
  const plume::RenderPushConstantRange transfer_push(0, 0, 0, 40, plume::RenderShaderStageFlag::PIXEL);
  p.transfer_layout = r.device->createPipelineLayout(plume::RenderPipelineLayoutDesc(&transfer_push, 1, &set_desc, 1, false, true));
  if (!p.set || !p.layout || !p.transfer_layout) return false;
  for (uint32_t ms = 0; ms < 2; ++ms) {
    plume::RenderGraphicsPipelineDesc d;
    d.pipelineLayout = p.layout.get();
    d.vertexShader = p.vs.get();
    d.pixelShader = p.ps[ms].get();
    d.primitiveTopology = plume::RenderPrimitiveTopology::TRIANGLE_LIST;
    d.cullMode = plume::RenderCullMode::NONE;
    d.renderTargetCount = 1;
    d.renderTargetFormat[0] = plume::RenderFormat::R32_FLOAT;
    d.renderTargetBlend[0] = plume::RenderBlendDesc::Copy();
    p.pipeline[ms] = r.device->createGraphicsPipeline(d);
    if (!p.pipeline[ms]) return false;
  }
  p.ok = true;
  REXLOG_WARN("AC6 VK resolve de profundidad: pase preparado");
  return true;
}

// E1.1: pase de gamma (tabla de 256 para 8_8_8_8 y PWL de 128x3 para 2_10_10_10), con la misma cuenta que
// apply_gamma_table/pwl del SDK. Lee la imagen por su índice en sets[0] y escribe en gamma.target.
bool PrepareGammaPass(Renderer& r) {
  auto& g = r.gamma;
  if (g.tried) return g.ok;
  g.tried = true;
  if (!PrepareDepthPass(r)) return false;  // su VS de pantalla completa
  static const char* kPs =
      "[[vk::binding(0, 0)]] Texture2D<float4> g_Tex[] : register(t0, space0);\n"
      "[[vk::binding(0, 1)]] StructuredBuffer<uint> g_Ramp : register(t0, space1);\n"
      "struct P { uint index; uint base; uint pwl; }; [[vk::push_constant]] P g_P;\n"
      "float4 main(float4 pos : SV_Position) : SV_Target {\n"
      "  float3 c = g_Tex[g_P.index].Load(int3(int2(pos.xy), 0)).rgb;\n"
      "  if (g_P.pwl == 0) {\n"
      "    uint3 i = min(uint3(c * 255.0 + 0.5), 255u);\n"
      "    uint3 e = uint3(g_Ramp[g_P.base + i.r] >> 20, g_Ramp[g_P.base + i.g] >> 10, g_Ramp[g_P.base + i.b]);\n"
      "    return float4(float3(e & 1023u) / 1023.0, 1.0);\n"
      "  }\n"
      "  uint3 x = min(uint3(c * 1023.0 + 0.5), 1023u);\n"
      "  float3 o;\n"
      "  [unroll] for (uint k = 0; k < 3; ++k) {\n"
      "    uint e = g_Ramp[g_P.base + 256 + (x[k] >> 3) * 3 + k];\n"
      "    o[k] = min((float((e >> 16) * (x[k] & 7u)) * 0.125 + float(e & 0xFFFFu)) * 1.52737048e-05, 1.0);\n"
      "  }\n"
      "  return float4(o, 1.0);\n"
      "}\n";
  std::vector<uint32_t> spirv;
  std::string errors;
  if (!shaders::CompileHlsl(kPs, true, spirv, errors)) {
    REXLOG_ERROR("AC6 VK gamma: no compila el shader: {}", errors);
    return false;
  }
  g.ps = r.device->createShader(spirv.data(), spirv.size() * 4, "main", plume::RenderShaderFormat::SPIRV);
  const plume::RenderDescriptorRange tex(plume::RenderDescriptorRangeType::TEXTURE, 0, kTextureDescriptors);
  const plume::RenderDescriptorRange buf(plume::RenderDescriptorRangeType::STRUCTURED_BUFFER, 0, 1);
  const plume::RenderDescriptorSetDesc sets[2] = {plume::RenderDescriptorSetDesc(&tex, 1, true, kTextureDescriptors),
                                                  plume::RenderDescriptorSetDesc(&buf, 1)};
  const plume::RenderPushConstantRange push(0, 0, 0, 12, plume::RenderShaderStageFlag::PIXEL);
  g.layout = r.device->createPipelineLayout(plume::RenderPipelineLayoutDesc(&push, 1, sets, 2, false, true));
  g.ramp_set = r.device->createDescriptorSet(sets[1]);
  const uint64_t bytes = uint64_t(Renderer::GammaPass::kSlots) * Renderer::GammaPass::kWords * 4;
  g.ramp = r.device->createBuffer(plume::RenderBufferDesc::UploadBuffer(bytes, plume::RenderBufferFlag::STORAGE));
  g.ramp_map = g.ramp ? static_cast<uint32_t*>(g.ramp->map()) : nullptr;
  if (!g.ps || !g.layout || !g.ramp_set || !g.ramp_map) return false;
  const plume::RenderBufferStructuredView view(4);
  g.ramp_set->setBuffer(0, g.ramp.get(), bytes, &view);
  const plume::RenderFormat formats[2] = {plume::RenderFormat::R8G8B8A8_UNORM, plume::RenderFormat::R10G10B10A2_UNORM};
  for (uint32_t i = 0; i < 2; ++i) {
    plume::RenderGraphicsPipelineDesc d;
    d.pipelineLayout = g.layout.get();
    d.vertexShader = r.depth_pass.vs.get();
    d.pixelShader = g.ps.get();
    d.primitiveTopology = plume::RenderPrimitiveTopology::TRIANGLE_LIST;
    d.cullMode = plume::RenderCullMode::NONE;
    d.renderTargetCount = 1;
    d.renderTargetFormat[0] = formats[i];
    d.renderTargetBlend[0] = plume::RenderBlendDesc::Copy();
    g.pipeline[i] = r.device->createGraphicsPipeline(d);
    if (!g.pipeline[i]) return false;
  }
  g.ok = true;
  REXLOG_WARN("AC6 VK gamma: pase preparado");
  return true;
}

// Aplica la gamma del juego a la imagen que se va a presentar. nullptr: no se aplica.
std::unique_ptr<plume::RenderTexture> CreateTargetTexture(Renderer& r, const plume::RenderTextureDesc& desc) {
  std::unique_ptr<plume::RenderTexture> t;
  const auto t0 = std::chrono::steady_clock::now();
  if (r.target_pool) t = r.target_pool->createTexture(desc);
  if (t && !static_cast<plume::VulkanTexture*>(t.get())->vk) t.reset();  // no cupo o el tipo de memoria no sirve
  const auto t1 = std::chrono::steady_clock::now();
  const bool fallback = !t;
  if (!t) t = r.device->createTexture(desc);
  const auto t2 = std::chrono::steady_clock::now();
  if (t2 - t0 > std::chrono::milliseconds(10))  // tirón al empezar a volar: ~130 ms por imagen con memoria dedicada (15/12/2026)
  {
    VmaStatistics st{};
    if (r.target_pool) {
      auto* pool = static_cast<plume::VulkanPool*>(r.target_pool.get());
      vmaGetPoolStatistics(pool->device->allocator, pool->vk, &st);
    }
    REXLOG_WARN("AC6 VK destino {}x{}: reserva {:.1f} ms{}, aparte {:.1f} ms; reserva de destinos con {} bloques ({} MB) "
                "y {} MB usados", desc.width, desc.height, std::chrono::duration<double, std::milli>(t1 - t0).count(),
                fallback ? " (no cupo)" : "", std::chrono::duration<double, std::milli>(t2 - t1).count(), st.blockCount,
                st.blockBytes >> 20, st.allocationBytes >> 20);
  }
  return t;
}

plume::RenderTexture* ApplyGamma(Renderer& r, Renderer::Resolved& src, bool disc_movie) {
  // En las películas, NIS recibe RGB con gamma aunque el escalador elegido sea temporal.
  if (!REXCVAR_GET(ac6_vk_gamma) || (!disc_movie && rex::graphics::ac6fsr::Active()))
    return nullptr;
  if (!src.descriptor || !src.texture || !PrepareGammaPass(r)) return nullptr;
  auto& g = r.gamma;
  g.generation = present::GammaRamp(g.table, g.pwl);
  if (!g.generation) return nullptr;  // el CP aún no ha dado la rampa
  const bool ten = src.format == plume::RenderFormat::R10G10B10A2_UNORM;
  if (!g.target || g.w != src.width || g.h != src.height || g.format != src.format) {
    if (g.target) {
      r.retired_framebuffers.emplace_back(std::move(g.fb), r.frame_number);
      r.retired_textures.push_back({std::move(g.target), nullptr, 0, 0, r.frame_number});
    }
    g.target = CreateTargetTexture(r, plume::RenderTextureDesc::ColorTarget(src.width, src.height, src.format));
    if (!g.target) return nullptr;
    const plume::RenderTexture* t = g.target.get();
    g.fb = r.device->createFramebuffer(plume::RenderFramebufferDesc(&t, 1));
    if (!g.fb) {
      g.target.reset();
      return nullptr;
    }
    g.w = src.width;
    g.h = src.height;
    g.format = src.format;
  }
  const uint32_t slot = uint32_t(r.frame_number % Renderer::GammaPass::kSlots);
  const uint32_t base = slot * Renderer::GammaPass::kWords;
  std::memcpy(g.ramp_map + base, g.table, sizeof(g.table));
  std::memcpy(g.ramp_map + base + 256, g.pwl, sizeof(g.pwl));
  plume::RenderCommandList& list = r.List();
  list.barriers(plume::RenderBarrierStage::GRAPHICS,
                plume::RenderTextureBarrier(g.target.get(), plume::RenderTextureLayout::COLOR_WRITE));
  list.setFramebuffer(g.fb.get());
  list.setViewports(plume::RenderViewport(0, 0, float(g.w), float(g.h)));
  list.setScissors(plume::RenderRect(0, 0, int32_t(g.w), int32_t(g.h)));
  list.setPipeline(g.pipeline[ten ? 1 : 0].get());
  list.setGraphicsPipelineLayout(g.layout.get());
  list.setGraphicsDescriptorSet(r.sets[0].get(), 0);
  list.setGraphicsDescriptorSet(g.ramp_set.get(), 1);
  const uint32_t push[3] = {src.descriptor, base, ten ? 1u : 0u};
  list.setGraphicsPushConstants(0, push, 0, sizeof(push));
  list.drawInstanced(3, 1, 0, 0);
  list.setFramebuffer(nullptr);
  list.barriers(plume::RenderBarrierStage::GRAPHICS,
                plume::RenderTextureBarrier(g.target.get(), plume::RenderTextureLayout::SHADER_READ));
  // El estado que el renderer guarda de la lista ya no vale.
  r.current_fb = nullptr;
  r.current_pipeline = nullptr;
  r.sets_bound = false;
  r.current_viewport.fill(-1.0f);
  r.current_scissor.fill(-1);
  ++g.frames;
  if (g.logged != g.generation) {
    g.logged = g.generation;
    REXLOG_WARN("AC6 VK gamma: rampa {} aplicada en Vulkan ({}, {}x{}; tabla[128]={:08X}, pwl[64]={:08X})",
                g.generation, ten ? "PWL 2_10_10_10" : "tabla 8_8_8_8", g.w, g.h, g.table[128], g.pwl[64 * 3]);
  }
  return g.target.get();
}

// Retira la textura de un destino de resolve y sus vistas.
void RetireResolved(Renderer& r, Renderer::Resolved& d) {
  for (auto& v : d.views) r.retired_textures.push_back({nullptr, std::move(v.view), v.descriptor, 0, r.frame_number});
  d.views.clear();
  if (d.framebuffer) r.retired_framebuffers.emplace_back(std::move(d.framebuffer), r.frame_number);
  if (d.texture) r.retired_textures.push_back({std::move(d.texture), std::move(d.view), d.descriptor, 0, r.frame_number});
  d.descriptor = 0;
  d.levels = 1;
}

static bool SelectResolveTarget(Renderer& r, uint32_t base, Renderer::Resolved& d, bool depth) {
  bool restored = false;
  if ((d.texture && bool(d.framebuffer) != depth) || (!d.texture && r.resolve_alternates.contains(base))) {
    auto& alternate = r.resolve_alternates[base];
    if (alternate.texture && bool(alternate.framebuffer) != depth) RetireResolved(r, alternate);
    std::swap(d, alternate);
    restored = bool(d.texture);
    // La textura se reutiliza, pero la huella describe la escritura nueva.
    d.guest_base = 0;
  }
  d.used_frame = r.frame_number;
  return restored;
}

// Descriptor de un destino de resolve con el swizzle de la constante de fetch que lo lee. Si el
// resolve intercambia R y B, la imagen guarda el orden del render y el swizzle se deshace aquí.
uint32_t ResolvedView(Renderer& r, Renderer::Resolved& d, uint32_t sw) {
  const bool single = d.format == plume::RenderFormat::R32_FLOAT;
  uint32_t eff = 0;
  for (uint32_t k = 0; k < 4; ++k) {
    uint32_t c = (sw >> (3 * k)) & 7;
    if (single) c = c < 4 ? 0 : c;
    else if (d.swap_rb && c == 0) c = 2;
    else if (d.swap_rb && c == 2) c = 0;
    eff |= c << (3 * k);
  }
  if (eff == (0u | 1u << 3 | 2u << 6 | 3u << 9)) return d.descriptor;
  for (const auto& v : d.views)
    if (v.swizzle == eff) return v.descriptor;
  if (r.free_descriptors[0].empty()) return d.descriptor;
  auto vd = plume::RenderTextureViewDesc::Texture2D(d.format);
  vd.componentMapping = plume::RenderComponentMapping(SwizzleOf(eff), SwizzleOf(eff >> 3), SwizzleOf(eff >> 6),
                                                      SwizzleOf(eff >> 9));
  auto view = d.texture->createTextureView(vd);
  if (!view) return d.descriptor;
  const uint32_t descriptor = r.free_descriptors[0].back();
  r.free_descriptors[0].pop_back();
  r.sets[0]->setTexture(descriptor, d.texture.get(), plume::RenderTextureLayout::SHADER_READ, view.get());
  d.views.push_back({eff, descriptor, std::move(view)});
  return descriptor;
}
ResolveArea AreaOf(const Cmd& c, const Image& src, uint32_t dw, uint32_t dh) {
  ResolveArea a{0, 0, c.dest_x, c.dest_y, int32_t(src.key.pitch), int32_t(src.key.height)};
  if (c.rect_count) {
    a.sx = std::max(0, c.rects[0][0]);
    a.sy = std::max(0, c.rects[0][1]);
    a.w = std::min<int32_t>(c.rects[0][2], int32_t(src.key.pitch)) - a.sx;
    a.h = std::min<int32_t>(c.rects[0][3], int32_t(src.key.height)) - a.sy;
  }
  a.w = std::min(a.w, int32_t(dw) - a.dx);
  a.h = std::min(a.h, int32_t(dh) - a.dy);
  return a;
}

// Resolve de un bloque del tiling por su alias: el rectángulo es del bloque y el punto de destino, su
// sitio en la superficie completa.
Cmd AliasResolve(Renderer& r, const Cmd& c, const Image& src) {
  Cmd e = c;
  if (!r.tiling || !r.alias_keys.count(src.key)) return e;
  if (!e.rect_count) {
    e.rect_count = 1;
    e.rects[0][0] = e.rects[0][1] = 0;
    e.rects[0][2] = r.tile_rects[0][2] - r.tile_rects[0][0];
    e.rects[0][3] = int32_t(src.key.height);
  }
  e.rects[0][0] += c.dest_x, e.rects[0][2] += c.dest_x;
  e.rects[0][1] += c.dest_y, e.rects[0][3] += c.dest_y;
  return e;
}
// Huella de la memoria del juego que respalda el destino (ver GetTexture).
void NoteGuest(Renderer& r, Renderer::Resolved& d, const rex::graphics::xenos::xe_gpu_texture_fetch_t& f,
               uint32_t base) {
  if (d.checked_frame == r.frame_number && d.guest_base == base) return;
  const auto* info = rex::graphics::FormatInfo::Get(uint32_t(f.format));
  const uint64_t bytes = info ? uint64_t(f.pitch << 5) * (f.size_2d.height + 1) * info->bits_per_pixel / 8 : 0;
  d.guest_base = base;
  d.guest_bytes = bytes && base + bytes <= kPhysicalMemorySize ? uint32_t(bytes) : 0;
  d.sample = d.guest_bytes ? SampleHash(g_memory->physical_membase() + base, d.guest_bytes) : 0;
  d.checked_frame = r.frame_number;
}

// Resolve de la profundidad a la textura del juego (la muestra 0, como valor en R32_FLOAT; los
// shaders de AC6 la leen como k_24_8 en .x).
bool ResolveDepth(Renderer& r, const Cmd& c) {
  if (PassTimes()) PassMark(r, "resolve Z " + Describe(c.keys[4]));
  if (!(c.mask & 0x10) || !PrepareDepthPass(r)) return false;
  Image* src = Lookup(r, c.keys[4]);
  if (!src || !src->texture || src->index >= kMaxImages) return false;
  uint32_t words[6];
  for (uint32_t i = 0; i < 6; ++i) words[i] = c.fetch[i];
  rex::graphics::xenos::xe_gpu_texture_fetch_t f;
  std::memcpy(&f, words, sizeof(f));
  const uint32_t base = (uint32_t(f.base_address) << 12) & 0x1FFFFFFFu;
  if (f.type != rex::graphics::xenos::FetchConstantType::kTexture || !base) {
    ++r.resolve_bad_dest;
    return true;
  }
  auto& p = r.depth_pass;
  if (!src->sampled_view) {
    src->sampled_view = src->texture->createTextureView(plume::RenderTextureViewDesc::Texture2D(src->format));
    if (!src->sampled_view) return false;
    p.set->setTexture(src->index, src->texture.get(), plume::RenderTextureLayout::SHADER_READ, src->sampled_view.get());
  }
  auto& d = r.resolved[base];
  constexpr auto kFormat = plume::RenderFormat::R32_FLOAT;
  const uint32_t gw = f.size_2d.width + 1, gh = f.size_2d.height + 1;
  const uint32_t dw = std::max(1u, uint32_t(std::lround(gw * Scale()))), dh = std::max(1u, uint32_t(std::lround(gh * Scale())));
  const ResolveArea area = AreaOf(AliasResolve(r, c, *src), *src, gw, gh);
  if (area.w <= 0 || area.h <= 0) return true;
  // Un resolve de color del mismo formato no tiene framebuffer para escribir la profundidad.
  const bool restored = SelectResolveTarget(r, base, d, true);
  if (!d.texture || !d.framebuffer || d.width != dw || d.height != dh || d.format != kFormat) {
    RetireResolved(r, d);
    if (r.free_descriptors[0].empty()) return true;
    d.swap_rb = false;
    d.texture = CreateTargetTexture(r, plume::RenderTextureDesc::ColorTarget(dw, dh, kFormat));
    if (!d.texture) return true;
    ++r.resolve_targets_created;
    d.view = d.texture->createTextureView(plume::RenderTextureViewDesc::Texture2D(kFormat));
    const plume::RenderTexture* attachments[1] = {d.texture.get()};
    d.framebuffer = r.device->createFramebuffer(plume::RenderFramebufferDesc(attachments, 1, nullptr));
    d.width = dw;
    d.height = dh;
    d.format = kFormat;
    d.descriptor = r.free_descriptors[0].back();
    r.free_descriptors[0].pop_back();
    r.sets[0]->setTexture(d.descriptor, d.texture.get(), plume::RenderTextureLayout::SHADER_READ, d.view.get());
  } else if (restored) {
    ++r.resolve_targets_reused;
  }
  if (!d.framebuffer) return true;
  NoteGuest(r, d, f, base);
  plume::RenderCommandList& list = r.List();
  ModelRead(r, *src);
  Transition(r, *src, plume::RenderTextureLayout::SHADER_READ);
  list.barriers(plume::RenderBarrierStage::GRAPHICS,
                plume::RenderTextureBarrier(d.texture.get(), plume::RenderTextureLayout::COLOR_WRITE));
  list.setFramebuffer(d.framebuffer.get());
  r.current_fb = d.framebuffer.get();
  list.setViewports(plume::RenderViewport(0, 0, float(d.width), float(d.height)));
  const double sc = Scale();
  const int32_t dx0 = int32_t(std::lround(area.dx * sc)), dy0 = int32_t(std::lround(area.dy * sc));
  list.setScissors(plume::RenderRect(dx0, dy0, int32_t(std::lround((area.dx + area.w) * sc)),
                                     int32_t(std::lround((area.dy + area.h) * sc))));
  r.current_viewport.fill(-1.0f);
  r.current_scissor.fill(-1);
  const uint32_t ms = src->key.samples != 0 ? 1 : 0;
  list.setPipeline(p.pipeline[ms].get());
  r.current_pipeline = p.pipeline[ms].get();
  list.setGraphicsPipelineLayout(p.layout.get());
  list.setGraphicsDescriptorSet(p.set.get(), 0);
  r.sets_bound = false;  // el siguiente draw vuelve a enlazar el layout y los conjuntos del juego
  const int32_t push[3] = {int32_t(src->index), int32_t(std::lround(area.sx * sc)) - dx0,
                           int32_t(std::lround(area.sy * sc)) - dy0};
  list.setGraphicsPushConstants(0, push, 0, sizeof(push));
  list.drawInstanced(3, 1, 0, 0);
  list.barriers(plume::RenderBarrierStage::GRAPHICS,
                plume::RenderTextureBarrier(d.texture.get(), plume::RenderTextureLayout::SHADER_READ));
  ++r.resolve_depth;
  if (gw == 1280 && gh == 720) r.fsr_depth = base;
  if (r.trace && !r.trace_dir.empty() && r.trace_seq < 200) {
    char n[96];
    std::snprintf(n, sizeof(n), "vk-paso-%03u-Z-%08X-%ux%u.bmp", r.trace_seq++, base, d.width, d.height);
    const auto u8 = (std::filesystem::u8path(r.trace_dir) / n).u8string();
    DumpResolved(r, d, std::string(u8.begin(), u8.end()));
  }
  return true;
}

// Paso 15: Resolve de RT0 a la textura del juego `dest` (objeto D3DTexture: la constante de fetch
// está en +0x1C, tras D3DResource y MipFlush). Copia la imagen entera en la GPU.
// Texels de `n` del juego a escala `sc` que un dibujo a tamaño completo llega a cubrir: un píxel se
// dibuja si su centro queda dentro, así que el empate (1 x 1,5) se redondea hacia abajo. Redondeando
// hacia arriba, la luminancia 1x1 de la exposición era de 2x2 con tres píxeles de basura de la EDRAM, y
// la imagen se oscurecía o aclaraba de golpe.
uint32_t ScaledTexels(double n, double sc) { return uint32_t(std::max(1.0, std::ceil(n * sc - 0.5))); }

void ResolveToTexture(Renderer& r, const Cmd& c) {
  if (!c.a || !g_memory || !r.sets[0]) return;
  if ((c.flags & 7) == 4) {  // origen: profundidad
    if (!ResolveDepth(r, c)) ++r.resolve_skipped_depth;
    return;
  }
  if (!(c.mask & 1)) {
    ++r.resolve_skipped_depth;
    return;
  }
  Image* src = Lookup(r, c.keys[c.flags & 3]);
  if (!src) src = Lookup(r, c.keys[0]);
  if (!src) return;
  uint32_t words[6];
  for (uint32_t i = 0; i < 6; ++i) words[i] = c.fetch[i];
  rex::graphics::xenos::xe_gpu_texture_fetch_t f;
  std::memcpy(&f, words, sizeof(f));
  const uint32_t base = (uint32_t(f.base_address) << 12) & 0x1FFFFFFFu;  // física, como en la GPU
  static int s_logged = 0;
  if (s_logged < 4) {
    ++s_logged;
    REXLOG_WARN("AC6 VK resolve: destino 0x{:08X}: tipo {}, formato {}, {}x{}, base 0x{:08X}; origen {}x{} "
                "(formato plume {})", c.a, uint32_t(f.type), uint32_t(f.format), f.size_2d.width + 1,
                f.size_2d.height + 1, base, src->width, src->height, uint32_t(src->format));
  }
  if (f.type != rex::graphics::xenos::FetchConstantType::kTexture || !base) {
    ++r.resolve_bad_dest;
    return;
  }
  const uint32_t level = c.dest_level;
  auto& d = r.resolved[base];
  const uint32_t fw = f.size_2d.width + 1, fh = f.size_2d.height + 1;
  const double sc = Scale();
  const uint32_t tw = ScaledTexels(fw, sc), th = ScaledTexels(fh, sc);
  const uint32_t max_levels = uint32_t(std::bit_width(std::max(tw, th)));
  const uint32_t levels = std::min<uint32_t>(f.mip_address ? uint32_t(f.mip_max_level) + 1 : 1, max_levels);
  if (level >= std::max(levels, d.levels)) return;
  const uint32_t gw = std::max(fw >> level, 1u), gh = std::max(fh >> level, 1u);
  const uint32_t dw = std::max(tw >> level, 1u), dh = std::max(th >> level, 1u);
  const ResolveArea area = AreaOf(AliasResolve(r, c, *src), *src, gw, gh);
  if (area.w <= 0 || area.h <= 0) return;
  const bool restored = SelectResolveTarget(r, base, d, false);
  if (PassTimes()) {
    PassMark(r, fmt::format("resolve {}", Describe(src->key)));
    if (!d.reads && d.writes) ++r.unread[fmt::format("{:08X} {}x{} <- {}", base, fw, fh, Describe(src->key))];
    d.reads = 0;
    ++d.writes;
  }
  if (!d.texture || d.framebuffer || d.width != tw || d.height != th || d.format != src->format || d.levels < levels) {
    RetireResolved(r, d);
    if (r.free_descriptors[0].empty()) return;
    d.texture = CreateTargetTexture(r, plume::RenderTextureDesc::Texture2D(tw, th, levels, src->format));
    if (!d.texture) return;
    ++r.resolve_targets_created;
    d.view = d.texture->createTextureView(plume::RenderTextureViewDesc::Texture2D(src->format));
    d.width = tw;
    d.height = th;
    d.levels = levels;
    d.format = src->format;
    d.descriptor = r.free_descriptors[0].back();
    r.free_descriptors[0].pop_back();
    r.sets[0]->setTexture(d.descriptor, d.texture.get(), plume::RenderTextureLayout::SHADER_READ, d.view.get());
  } else if (restored) {
    ++r.resolve_targets_reused;
  }
  {
    const uint32_t sw = (f.dword_3 >> 1) & 0xFFF;
    d.swap_rb = (sw & 7) == 2 && ((sw >> 6) & 7) == 0;
  }
  NoteGuest(r, d, f, base);
  plume::RenderCommandList& list = r.List();
  ModelRead(r, *src);
  const bool msaa = src->key.samples != 0;
  if (msaa && level) return;  // sin niveles con MSAA (AC6 no los usa)
  const int32_t sx0 = int32_t(std::lround(area.sx * sc)), sy0 = int32_t(std::lround(area.sy * sc));
  const int32_t dx0 = int32_t(std::lround(area.dx * sc)), dy0 = int32_t(std::lround(area.dy * sc));
  const int32_t w = std::min({int32_t(ScaledTexels(area.w, sc)), int32_t(src->width) - sx0, int32_t(dw) - dx0});
  const int32_t h = std::min({int32_t(ScaledTexels(area.h, sc)), int32_t(src->height) - sy0, int32_t(dh) - dy0});
  if (w <= 0 || h <= 0) return;
  Transition(r, *src, msaa ? plume::RenderTextureLayout::RESOLVE_SOURCE : plume::RenderTextureLayout::COPY_SOURCE);
  list.barriers(plume::RenderBarrierStage::COPY,
                plume::RenderTextureBarrier(d.texture.get(), msaa ? plume::RenderTextureLayout::RESOLVE_DEST
                                                                  : plume::RenderTextureLayout::COPY_DEST));
  if (msaa) {
    const plume::RenderRect rect(sx0, sy0, sx0 + w, sy0 + h);
    list.resolveTextureRegion(d.texture.get(), uint32_t(dx0), uint32_t(dy0), src->texture.get(), &rect);
  } else {
    const plume::RenderBox box(sx0, sy0, sx0 + w, sy0 + h);
    list.copyTextureRegion(plume::RenderTextureCopyLocation::Subresource(d.texture.get(), level),
                           plume::RenderTextureCopyLocation::Subresource(src->texture.get()), uint32_t(dx0),
                           uint32_t(dy0), 0, &box);
  }
  if (fw == 1 && fh == 1 && d.format == plume::RenderFormat::R32_FLOAT && !REXCVAR_GET(ac6_vk_exposure_log).empty()) {
    FrameSlot& fs = r.slots[r.slot];
    if (!fs.lum) fs.lum = r.device->createBuffer(plume::RenderBufferDesc::ReadbackBuffer(64 * 4 * 8));
    if (fs.lum && fs.lum_base.size() < 8) {
      list.barriers(plume::RenderBarrierStage::COPY,
                    plume::RenderTextureBarrier(d.texture.get(), plume::RenderTextureLayout::COPY_SOURCE));
      const plume::RenderBox one(0, 0, 1, 1);
      list.copyTextureRegion(plume::RenderTextureCopyLocation::PlacedFootprint(fs.lum.get(), d.format, 1, 1, 1, 64, 256 * fs.lum_base.size()),
                             plume::RenderTextureCopyLocation::Subresource(d.texture.get()), 0, 0, 0, &one);
      fs.lum_base.push_back(base);
    }
  }
  list.barriers(plume::RenderBarrierStage::GRAPHICS,
                plume::RenderTextureBarrier(d.texture.get(), plume::RenderTextureLayout::SHADER_READ));
  ++r.resolve_copies;
  if (src == r.hud.image && !level) {
    if (r.hud.closed) r.hud.valid = false;
    r.hud.closed = true;
    r.hud.front = base;
    if (fw != 1280 || fh != 720) r.hud.valid = false;
  }
  if (!msaa && fw == 1280 && fh == 720 && !level && d.format == plume::RenderFormat::R8G8B8A8_UNORM &&
      r.fsr_color[0] != base) {
    r.fsr_color[1] = r.fsr_color[0];
    r.fsr_color[0] = base;
  }
  // Depuración: en el cuadro de la traza, cada resolve se vuelca en orden (la cadena entera).
  if (r.trace && !r.trace_dir.empty() && r.trace_seq < 200) {
    char n[96];
    std::snprintf(n, sizeof(n), "vk-paso-%03u-%08X-%ux%u.bmp", r.trace_seq++, base, d.width, d.height);
    const auto u8 = (std::filesystem::u8path(r.trace_dir) / n).u8string();
    DumpResolved(r, d, std::string(u8.begin(), u8.end()));
  }
}

// Muestra rápida de un bloque de memoria: 3 trozos de 1 KB (o el bloque entero si es pequeño).
uint64_t SampleHash(const uint8_t* p, uint32_t size) {
  constexpr uint32_t kChunk = 1024;
  if (size <= 3 * kChunk) return XXH3_64bits(p, size);
  const uint64_t a = XXH3_64bits(p, kChunk);
  const uint64_t b = XXH3_64bits(p + (size / 2 & ~63u), kChunk);
  const uint64_t c = XXH3_64bits(p + size - kChunk, kChunk);
  return a ^ (b * 0x9E3779B97F4A7C15ull) ^ (c * 0xC2B2AE3D27D4EB4Full);
}

// Clave a usar para una superficie: durante el tiling, las enlazadas al empezar pasan a tamaño
// completo.
SurfKey Expand(Renderer& r, const SurfKey& k) {
  if (!r.tiling) return k;
  for (uint32_t i = 0; i < 5; ++i)
    if (((r.tile_mask >> i) & 1) && r.tile_keys[i] == k) {
      SurfKey e = k;
      e.pitch = std::max(k.pitch, r.tile_width);
      e.height = std::max(k.height, r.tile_height);
      if (e == k) return k;
      r.tiled_keys.insert(e);
      return e;
    }
  // Misma EDRAM del bloque sin MSAA o con otro MSAA vertical (mismo pitch y mismas filas de muestras).
  for (uint32_t i = 0; i < 5; ++i) {
    if (!((r.tile_mask >> i) & 1)) continue;
    const SurfKey& t = r.tile_keys[i];
    if (t.base != k.base || t.depth != k.depth || t.format != k.format || t.pitch != k.pitch ||
        t.samples == k.samples || (t.samples >= 2) != (k.samples >= 2) || t.pitch >= r.tile_width)
      continue;
    const uint32_t ts = t.samples ? 2 : 1, ks = k.samples ? 2 : 1;
    if (t.height * ts != k.height * ks) continue;
    SurfKey e = k;
    e.pitch = r.tile_width;
    e.height = std::max(t.height, r.tile_height) * ts / ks;
    r.tiled_keys.insert(e);
    r.alias_keys.insert(e);
    return e;
  }
  return k;
}

// Copia de la orden con las claves ampliadas (borrados y resolves).
Cmd Expanded(Renderer& r, const Cmd& c) {
  Cmd e = c;
  for (uint32_t i = 0; i < 5; ++i)
    if ((c.mask >> i) & 1) e.keys[i] = Expand(r, c.keys[i]);
  return e;
}

void RebindKeys(Renderer& r) {
  for (uint32_t i = 0; i < 5; ++i) r.bound_keys[i] = Expand(r, r.bound_raw[i]);
}

}  // namespace ac6::vk::detail
