// Renderer Vulkan propio: grabación de cada draw: shaders, índices y vértices, constantes, HUD, FSR y arreglos por juego. Tipos y estado compartido en ac6_vk_internal.h. Código propio.
#include "ac6_vk_internal.h"

#include <plume_vulkan.h>

REXCVAR_DECLARE(bool, ac6_performance_mode);

namespace ac6::vk::detail {

// Paso 14: graba el draw (tras los pasos 11-13). Primero lo más sencillo: RT0 y profundidad.
// Puntero válido mientras no se vacíe la caché (hasta la próxima orden kShader).
const shaders::Translated* FindShader(Renderer& r, uint32_t object) {
  auto& memo = r.shader_memo[(object >> 4) & 255];
  if (memo.first == object && memo.second) return memo.second;
  if (const auto it = r.shader_cache.find(object); it != r.shader_cache.end()) {
    memo = {object, it->second.get()};
    return memo.second;
  }
  // Sin motor emulado de respaldo, esperar a la traducción (una vez) es mejor que no dibujar.
  auto t = shaders::FindObject(object, g_replaces ? 1000 : 0);
  if (!t) return nullptr;  // las aún sin traducir se vuelven a pedir
  return r.shader_cache.emplace(object, std::move(t)).first->second.get();
}

// Lista de rectángulos de Xenos: cada 3 vértices son 3 esquinas de un rectángulo. Se amplía en la
// CPU a 2 triángulos por rectángulo; el cuarto vértice es a + b - esquina en todos los atributos
// float (el de posición decide qué vértice es la esquina del ángulo recto: el opuesto a la arista
// más larga). Los vértices nuevos van al anillo del cuadro y sustituyen a los enlaces del draw.
// Devuelve cuántos vértices hay que dibujar (0: no se pudo).
uint32_t ExpandRects(Renderer& r, const Cmd& c) {
  const uint32_t rects = c.b / 3;
  if (!rects || r.draw_bindings.empty() || !g_memory) return 0;
  const uint8_t* pbase = g_memory->physical_membase();
  auto index = [&](uint32_t i) -> uint32_t {
    if (!c.flags) return c.c + i;
    const uint8_t* src = pbase + r.draw_index_guest;
    if (r.draw_index_32) return (rex::memory::load_and_swap<uint32_t>(src + i * 4) & 0x00FFFFFFu) + c.base_vertex;
    return rex::memory::load_and_swap<uint16_t>(src + i * 2) + c.base_vertex;
  };
  auto float_count = [](uint32_t f) -> uint32_t {
    switch (f) {
      case 36: return 1;
      case 37: return 2;
      case 57: return 3;
      case 38: return 4;
      default: return 0;
    }
  };
  const VertexAttribute* position = nullptr;
  for (const VertexAttribute& a : r.draw_attributes)
    if (a.usage == 0 && float_count(a.guest_format) >= 2) {
      position = &a;
      break;
    }
  // Esquina del ángulo recto de cada rectángulo: el vértice opuesto a la arista más larga.
  r.rect_corners.assign(rects, 0);
  if (position && position->binding < r.draw_bindings.size()) {
    const VertexBinding& pb = r.draw_bindings[position->binding];
    if (pb.guest && pb.stride && pb.stride <= 256) {
      for (uint32_t q = 0; q < rects; ++q) {
        float p[3][2];
        bool ok = true;
        for (uint32_t k = 0; k < 3 && ok; ++k) {
          const uint64_t at = uint64_t(pb.guest) + uint64_t(index(q * 3 + k)) * pb.stride;
          if (at + pb.stride > kPhysicalMemorySize) { ok = false; break; }
          uint8_t tmp[256];
          CopySwapped(tmp, pbase + at, pb.stride, pb.endian);
          std::memcpy(p[k], tmp + position->offset, 8);
        }
        if (!ok) return 0;
        auto d2 = [&](uint32_t i, uint32_t j) {
          const float dx = p[i][0] - p[j][0], dy = p[i][1] - p[j][1];
          return dx * dx + dy * dy;
        };
        const float e01 = d2(0, 1), e12 = d2(1, 2), e02 = d2(0, 2);
        r.rect_corners[q] = (e12 >= e01 && e12 >= e02) ? 0 : (e02 >= e01 ? 1 : 2);
      }
    }
  }
  FrameSlot& fs = r.slots[r.slot];
  const uint32_t count = rects * 6;
  for (uint32_t bi = 0; bi < r.draw_bindings.size(); ++bi) {
    VertexBinding& b = r.draw_bindings[bi];
    if (!b.stride || !b.guest) continue;  // ceros (entradas sin parche): se quedan igual
    const uint32_t stride = b.stride;
    r.rect_scratch.resize(size_t(count) * stride);
    uint8_t* out = r.rect_scratch.data();
    for (uint32_t q = 0; q < rects; ++q) {
      uint8_t* v[4];
      uint8_t tmp[3][256];
      if (stride > 256) return 0;
      for (uint32_t k = 0; k < 3; ++k) {
        const uint64_t at = uint64_t(b.guest) + uint64_t(index(q * 3 + k)) * stride;
        if (at + stride > kPhysicalMemorySize) return 0;
        CopySwapped(tmp[k], pbase + at, stride, b.endian);
      }
      const uint32_t corner = r.rect_corners[q];
      const uint32_t a = (corner + 1) % 3, bb = (corner + 2) % 3;
      uint8_t fourth[256];
      std::memcpy(fourth, tmp[a], stride);
      for (const VertexAttribute& at : r.draw_attributes) {
        if (at.binding != bi) continue;
        const uint32_t n = float_count(at.guest_format);
        for (uint32_t comp = 0; comp < n && at.offset + comp * 4 + 4 <= stride; ++comp) {
          float fa, fb, fc;
          std::memcpy(&fa, tmp[a] + at.offset + comp * 4, 4);
          std::memcpy(&fb, tmp[bb] + at.offset + comp * 4, 4);
          std::memcpy(&fc, tmp[corner] + at.offset + comp * 4, 4);
          const float fd = fa + fb - fc;
          std::memcpy(fourth + at.offset + comp * 4, &fd, 4);
        }
      }
      // (esquina, a, b) y (a, cuarto, b): misma orientación que el original.
      v[0] = tmp[corner];
      v[1] = tmp[a];
      v[2] = tmp[bb];
      v[3] = fourth;
      const uint8_t* order[6] = {v[0], v[1], v[2], v[1], v[3], v[2]};
      for (uint32_t k = 0; k < 6; ++k) std::memcpy(out + (size_t(q) * 6 + k) * stride, order[k], stride);
    }
    const uint32_t bytes = count * stride;
    const uint32_t at = (fs.vertices_used + 255) & ~255u;
    if (!fs.vertices_map || at + uint64_t(bytes) > kVertexRing) {
      ++r.vb_ring_overflows;
      return 0;
    }
    std::memcpy(fs.vertices_map + at, out, bytes);  // solo escritura en el anillo
    fs.vertices_used = at + bytes;
    b.buffer = fs.vertices.get();
    b.offset = at;
    b.shift = 0;
    b.size = bytes;
  }
  return count;
}

void BindIndices(Renderer& r, plume::RenderCommandList& list, const plume::RenderBuffer* buffer,
                 plume::RenderFormat format) {
  if (r.current_ib == buffer && r.current_ib_format == format) return;
  const plume::RenderIndexBufferView ib(buffer, kIndexRing, format);
  list.setIndexBuffer(&ib);
  r.current_ib = buffer;
  r.current_ib_format = format;
}

// Altura de la salida sobre 720: la interfaz aparte se dibuja como mínimo a esa resolución.
double HudScale() {
  static const double scale = [] {
    const double s = std::clamp(std::max(Scale(), OutputHeight() / 720.0), 0.5, 8.0);
    return std::lround(s * 720.0 / 2.0) * 2 / 720.0;
  }();
  return scale;
}

// La escena acaba de quedar completa en `color` (rectángulo que la trae tras los efectos): se guarda
// y empieza la capa de la interfaz.
void BeginHud(Renderer& r, Image& color) {
  auto& h = r.hud;
  h.image = nullptr;
  h.valid = h.closed = h.cleared = false;
  h.reopened = 0;
  h.draws = 0;
  h.pending.clear();
  const uint32_t w = uint32_t(std::lround(1280 * HudScale())), hh = uint32_t(std::lround(720 * HudScale()));
  if (!h.layer || h.w != w || h.h != hh) {
    h.layer = r.device->createTexture(
        plume::RenderTextureDesc::ColorTarget(w, hh, plume::RenderFormat::R8G8B8A8_UNORM));
    if (!h.layer) return;
    const plume::RenderTexture* t = h.layer.get();
    h.fb = r.device->createFramebuffer(plume::RenderFramebufferDesc(&t, 1));
    h.w = w;
    h.h = hh;
    if (!h.fb) return;
  }
  if (!h.scene || h.scene_w != color.width || h.scene_h != color.height || h.scene_format != color.format) {
    h.scene = r.device->createTexture(plume::RenderTextureDesc::Texture2D(color.width, color.height, 1, color.format));
    if (!h.scene) return;
    h.scene_w = color.width;
    h.scene_h = color.height;
    h.scene_format = color.format;
  }
  plume::RenderCommandList& list = r.List();
  Transition(r, color, plume::RenderTextureLayout::COPY_SOURCE);
  list.barriers(plume::RenderBarrierStage::COPY,
                plume::RenderTextureBarrier(h.scene.get(), plume::RenderTextureLayout::COPY_DEST));
  list.copyTextureRegion(plume::RenderTextureCopyLocation::Subresource(h.scene.get()),
                         plume::RenderTextureCopyLocation::Subresource(color.texture.get()));
  list.barriers(plume::RenderBarrierStage::GRAPHICS,
                plume::RenderTextureBarrier(h.scene.get(), plume::RenderTextureLayout::SHADER_READ));
  list.barriers(plume::RenderBarrierStage::GRAPHICS,
                plume::RenderTextureBarrier(h.layer.get(), plume::RenderTextureLayout::COLOR_WRITE));
  list.setFramebuffer(h.fb.get());
  list.clearColor(0, plume::RenderColor(0.0f, 0.0f, 0.0f, 1.0f));
  r.current_fb = h.fb.get();
  h.image = &color;
  h.valid = true;
}

// Mezcla con la que un draw de la interfaz se acumula en su capa: el color igual y, en alfa, lo que
// deja ver de la escena. Falso si depende de lo que haya debajo.
bool HudBlend(uint32_t blend, uint32_t& out) {
  const uint32_t src = blend & 0x1F, op = (blend >> 5) & 7, dst = (blend >> 8) & 0x1F;
  auto src_ok = [](uint32_t f) { return f <= 1 || (f >= 4 && f <= 7) || (f >= 12 && f <= 15); };
  auto dst_ok = [](uint32_t f) { return f <= 1 || f == 6 || f == 7 || f == 14 || f == 15; };
  if (op != 0 || !src_ok(src) || !dst_ok(dst)) return false;
  out = (blend & 0x1FFF) | (dst << 24);
  return true;
}

bool PrepareIds(Renderer& r) {
  auto& o = r.ids;
  if (!o.tried) {
    o.tried = true;
    std::vector<uint32_t> spirv;
    std::string errors;
    static const char* kPs =
        "struct P { uint2 vs; uint2 id; uint2 sh; }; [[vk::push_constant]] P g_P;\n"
        "float2 main(float4 pos : SV_Position) : SV_Target { return float2(float(g_P.id.x), pos.z); }\n";
    if (shaders::CompileHlsl(kPs, true, spirv, errors))
      o.ps = r.device->createShader(spirv.data(), spirv.size() * 4, "main", plume::RenderShaderFormat::SPIRV);
    else
      REXLOG_ERROR("AC6 VK objetos: no compila el shader: {}", errors);
    o.w = uint32_t(std::lround(1280 * Scale()));
    o.h = uint32_t(std::lround(720 * Scale()));
    if (o.ps) {
      o.color = r.device->createTexture(
          plume::RenderTextureDesc::ColorTarget(o.w, o.h, plume::RenderFormat::R32G32_FLOAT));
      o.depth = r.device->createTexture(
          plume::RenderTextureDesc::DepthTarget(o.w, o.h, plume::RenderFormat::D32_FLOAT));
      if (o.color && o.depth) {
        const plume::RenderTexture* t = o.color.get();
        o.fb = r.device->createFramebuffer(plume::RenderFramebufferDesc(&t, 1, o.depth.get()));
      }
    }
    o.ok = o.fb != nullptr;
  }
  return o.ok;
}

void RecordDraw(Renderer& r, const Cmd& c) {
  // Medir cuesta (varias lecturas del reloj por draw): solo uno de cada kProfEvery cuadros.
  const bool timed = r.frame_number % kProfEvery == 0;
  auto rt = timed ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
  auto rlap = [&](int i) {
    if (!timed) return;
    const auto n = std::chrono::steady_clock::now();
    r.rec_ns[i] += kProfEvery * uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(n - rt).count());
    rt = n;
  };
  const uint32_t prim = c.a;
  plume::RenderPrimitiveTopology topology;
  switch (prim) {  // D3DPRIMITIVETYPE de 360
    case 1: topology = plume::RenderPrimitiveTopology::TRIANGLE_LIST; break;  // puntos: quads en el VS
    case 2: topology = plume::RenderPrimitiveTopology::LINE_LIST; break;
    case 3: topology = plume::RenderPrimitiveTopology::LINE_STRIP; break;
    case 4: topology = plume::RenderPrimitiveTopology::TRIANGLE_LIST; break;
    case 5: topology = r.terrain_hd ? plume::RenderPrimitiveTopology::TRIANGLE_LIST : plume::RenderPrimitiveTopology::TRIANGLE_FAN; break;
    case 6: topology = plume::RenderPrimitiveTopology::TRIANGLE_STRIP; break;
    case 13: topology = plume::RenderPrimitiveTopology::TRIANGLE_LIST; break;  // quads: con índices
    case 8: topology = plume::RenderPrimitiveTopology::TRIANGLE_LIST; break;   // rectángulos: ampliados
    default:
      ++r.draws_skipped_prim;
      if (prim < r.skipped_prims.size()) ++r.skipped_prims[prim];
      return;  // puntos y rectángulos: más adelante
  }
  // Lista de quads: índices de 32 bits de dos triángulos por quad en el anillo del cuadro.
  uint32_t quad_index_offset = 0, quad_index_count = 0;
  if (prim == 13 || (prim == 1 && c.flags)) {
    FrameSlot& fs = r.slots[r.slot];
    const uint32_t quads = prim == 1 ? c.b : c.b / 4;
    const uint32_t at = (fs.indices_used + 3) & ~3u;
    if (!quads || !fs.indices_map || at + quads * 24ull > kIndexRing) {
      ++r.index_overflows;
      return;
    }
    auto* out = reinterpret_cast<uint32_t*>(fs.indices_map + at);
    // Se leen de la memoria del juego, no del anillo: este está en memoria de subida (combinación
    // de escritura, sin caché) y leerlo es muy lento.
    const uint8_t* src = g_memory->physical_membase() + r.draw_index_guest;
    auto index = [&](uint32_t i) -> uint32_t {
      if (!c.flags) return c.c + i;
      if (r.draw_index_32) return rex::memory::load_and_swap<uint32_t>(src + i * 4);
      return rex::memory::load_and_swap<uint16_t>(src + i * 2);
    };
    for (uint32_t q = 0; q < quads; ++q) {
      if (prim == 1) {  // el VS saca la esquina de índice % 6 y el vértice de índice / 6
        const uint32_t first = (index(q) + c.base_vertex) * 6;
        for (uint32_t e = 0; e < 6; ++e) out[q * 6 + e] = first + e;
        continue;
      }
      const uint32_t b = q * 4;
      // Diagonal 1-3: cambia la luz por vértice de las nubes.
      const uint32_t v[6] = {index(b), index(b + 1), index(b + 3), index(b + 1), index(b + 2), index(b + 3)};
      std::memcpy(out + q * 6, v, sizeof(v));
    }
    fs.indices_used = at + quads * 24;
    quad_index_offset = at;
    quad_index_count = quads * 6;
  }
  // Terreno HD: cada abanico de 10 índices son 9 muestras de una rejilla de 3x3.
  if (r.terrain_hd) {
    FrameSlot& fs = r.slots[r.slot];
    const uint32_t at = (fs.indices_used + 3) & ~3u;
    const uint8_t* src = g_memory->physical_membase() + r.draw_index_guest;
    const bool restart = (Reg(r, 0x2205) >> 21) & 1;
    const uint32_t reset = Reg(r, 0x2103) & (r.draw_index_32 ? 0xFFFFFFu : 0xFFFFu);
    if (!c.b || !fs.indices_map || at + uint64_t(c.b) * 12 > kIndexRing) {  // abanico: menos de 3 por índice
      ++r.index_overflows;
      return;
    }
    auto* out = reinterpret_cast<uint32_t*>(fs.indices_map + at);  // memoria de subida: solo escribir, y seguido
    uint32_t written = 0;
    auto expand = [&](auto get) {
      static constexpr uint8_t kHd[24] = {0, 3, 4, 0, 4, 1, 1, 4, 5, 1, 5, 2, 3, 6, 7, 3, 7, 4, 4, 7, 8, 4, 8, 5};
      uint32_t run[16], n = 0, first = 0, previous = 0;
      bool opened = false;  // más de 10: se escribe como abanico
      auto fan = [&](uint32_t v) {
        const uint32_t t[3] = {first, previous, v};
        std::memcpy(out + written, t, sizeof(t));
        written += 3;
        previous = v;
      };
      auto open = [&] {
        first = run[0];
        previous = run[1];
        for (uint32_t k = 2; k < n; ++k) fan(run[k]);
      };
      auto flush = [&] {
        if (!opened && n == 10) {
          uint32_t t[24];
          for (uint32_t k = 0; k < 24; ++k) t[k] = run[kHd[k]];
          std::memcpy(out + written, t, sizeof(t));
          written += 24;
        } else if (!opened && n > 2) {
          open();
        }
        n = 0;
        opened = false;
      };
      for (uint32_t i = 0; i < c.b; ++i) {
        const uint32_t v = get(i);
        if (restart && v == reset) {
          flush();
        } else if (opened) {
          fan(v);
        } else {
          run[n++] = v;
          if (n == 11) open(), opened = true;
        }
      }
      flush();
    };
    if (r.draw_index_32) expand([&](uint32_t i) { return rex::memory::load_and_swap<uint32_t>(src + i * 4) & 0xFFFFFFu; });
    else expand([&](uint32_t i) { return uint32_t(rex::memory::load_and_swap<uint16_t>(src + i * 2)); });
    if (!written) return;
    fs.indices_used = at + written * 4;
    quad_index_offset = at;
    quad_index_count = written;
  }
  uint32_t rect_vertices = 0;
  if (prim == 8) {
    rect_vertices = r.rect_vertices;
    if (!rect_vertices) {
      ++r.draws_skipped_prim;
      ++r.skipped_prims[8];
      return;
    }
  }
  if (r.trace) {
    // ac6_vk_skip_ps: uno o varios objetos de shader (hexadecimal, separados por comas).
    static std::vector<uint32_t> skip;
    static bool once = false;
    if (!once) {
      once = true;
      const std::string list = REXCVAR_GET(ac6_vk_skip_ps);
      for (const char* p = list.c_str(); *p;) {
        char* end = nullptr;
        const uint32_t v = uint32_t(std::strtoul(p, &end, 16));
        if (end == p) break;
        if (v) skip.push_back(v);
        p = *end == ',' ? end + 1 : end;
      }
    }
    for (const uint32_t s : skip)
      if (r.state[kStatePixelShader] == s || r.state[kStateVertexShader] == s) return;
    // Depuración (ac6_vk_skip_draws): quita un rango de draws por número; se cuenta igual para que la
    // numeración no cambie. Sirve para buscar qué draw dibuja un fallo en una reproducción.
    static uint64_t skip_from = 0, skip_to = 0;
    static bool skip_read = false;
    if (!skip_read) {
      skip_read = true;
      const std::string range = REXCVAR_GET(ac6_vk_skip_draws);
      if (!range.empty()) {
        char* end = nullptr;
        skip_from = std::strtoull(range.c_str(), &end, 10);
        skip_to = end && *end == '-' ? std::strtoull(end + 1, nullptr, 10) : skip_from;
      }
    }
    if (skip_from && r.draws_done >= skip_from && r.draws_done <= skip_to) {
      r.trace_log += fmt::format("  draw {} QUITADO (ac6_vk_skip_draws)\n", r.draws_done);
      ++r.draws_done;
      return;
    }
    r.trace_log += fmt::format("  draw {} vs {:08X} ps {:08X} prim {} n {} ini {} base {} idx {} z {:08X} mezcla {:08X} cc {:08X} modo {:08X} ocl {:08X}\n", r.draws_done,
                               r.state[kStateVertexShader], r.state[kStatePixelShader], prim, c.b, c.c, c.base_vertex, c.flags,
                               Reg(r, 0x2200), Reg(r, 0x2201), Reg(r, 0x2202), Reg(r, 0x2205), Reg(r, 0x2104));
  }
  if (r.trace) {
    const auto tvs = FindShader(r, r.state[kStateVertexShader]);
    const auto tps = FindShader(r, r.state[kStatePixelShader]);
    std::string t;
    t += fmt::format(" reset {:08X}", Reg(r, 0x2103));
    if (tvs)
      for (size_t i = 0; i < r.vertex_fetches; ++i)
        t += fmt::format(" v{}[info {:08X} fmt {} sg {} nm {} z{} +{} bytes {}]", i, r.vertex_info[i], (r.vertex_info[i] >> 12) & 63, (r.vertex_info[i] >> 18) & 1, (r.vertex_info[i] >> 19) & 1,
                         r.vertex_fetch[4 * i + 3] >> 24, r.vertex_fetch[4 * i + 3] & 0xFFFFFF, r.vertex_fetch[4 * i + 2]);
    for (const auto& sh : {tvs, tps})
    if (sh)
      for (const auto& u : sh->textures) {
        const uint32_t* w = &r.state[kStateFetch + 6 * u.slot];
        t += fmt::format(" t{}[{} d{} s{} info {:08X}: {:08X} {:08X} {:08X} {:08X} {:08X} {:08X}]", u.slot, u.dimension, r.draw_tex[(u.dimension - 1) * 32 + u.slot], r.draw_tex[96 + u.slot], r.texture_info[u.slot], w[0], w[1], w[2], w[3], w[4], w[5]);
      }
    r.trace_log += "    " + t + "\n";
    // Depuración (ac6_vk_dump_draw): índices, vértices y constantes del VS de un draw, en la traza.
    if (REXCVAR_GET(ac6_vk_dump_draw) > 0 && r.draws_done == uint64_t(REXCVAR_GET(ac6_vk_dump_draw))) {
      std::string d = fmt::format("    VOLCADO draw {}: índices de {} bits en 0x{:08X}, reinicio {} (0x{:X}), VTE {:08X}, CLIP_CNTL {:08X}, SC_MODE {:08X}, DEPTHCONTROL {:08X}\n     ",
                                  r.draws_done, r.draw_index_32 ? 32 : 16, r.draw_index_guest,
                                  (Reg(r, 0x2205) >> 21) & 1, Reg(r, 0x2103), Reg(r, 0x2206), Reg(r, 0x2204),
                                  Reg(r, 0x2205), Reg(r, 0x2200));
      if (c.flags && r.draw_index_guest)
        for (uint32_t i = 0; i < c.b && i < 65536; ++i) {
          const uint8_t* p = g_memory->physical_membase() + r.draw_index_guest;
          const uint32_t v = r.draw_index_32 ? rex::memory::load_and_swap<uint32_t>(p + 4 * i)
                                             : rex::memory::load_and_swap<uint16_t>(p + 2 * i);
          d += fmt::format(" {}", v);
        }
      d += "\n    constantes VS (c0-c255, las que recibe el shader):";
      for (uint32_t k = 0; k < 256 * 4; ++k) {
        float f;
        std::memcpy(&f, &r.consts[k], 4);
        d += fmt::format("{}{:.6g}", k % 4 ? " " : fmt::format("\n     c{}:", k / 4), f);
      }
      d += "\n";
      for (size_t b = 0; b < r.draw_bindings.size(); ++b) {
        const VertexBinding& vb = r.draw_bindings[b];
        if (!vb.guest || !vb.stride) continue;
        const uint32_t words = std::min<uint32_t>(vb.stride / 4, 8);
        const uint32_t count = std::min<uint32_t>(16384, (vb.size ? vb.size : 16384) / vb.stride);
        d += fmt::format("    enlace {}: 0x{:08X}, zancada {} B, {} B, endian {}\n", b, vb.guest, vb.stride, vb.size, vb.endian);
        for (uint32_t e = 0; e < count; ++e) {
          const uint8_t* p = g_memory->physical_membase() + (vb.guest & 0x1FFFFFFFu) + uint64_t(e) * vb.stride;
          d += fmt::format("     [{}]", e);
          for (uint32_t w = 0; w < words; ++w) {
            const uint32_t u = rex::memory::load_and_swap<uint32_t>(p + 4 * w);
            float f;
            std::memcpy(&f, &u, 4);
            d += fmt::format(" {:.6g}", f);
          }
          d += "\n";
        }
      }
      r.trace_log += d;
    }
  }
  const uint32_t vte = Reg(r, 0x2206);  // PA_CL_VTE_CNTL
  if ((vte & 0x3F) != 0x3F) {
    ++r.draws_skipped_screen;  // coordenadas de pantalla: hace falta otra transformación
    return;
  }
  const auto vs = FindShader(r, r.state[kStateVertexShader]);
  const auto ps = FindShader(r, r.state[kStatePixelShader]);
  const bool no_ps = r.state[kStatePixelShader] == 0;  // solo profundidad
  if (!vs || !vs->ok || (!no_ps && (!ps || !ps->ok))) {
    ++r.draws_no_pipeline;
    return;
  }
  // Destinos: RT0 y la profundidad, si son del mismo tamaño.
  Image* color = (r.bound_mask & 1) ? Lookup(r, r.bound_keys[0]) : nullptr;
  Image* depth = (r.bound_mask & 0x10) ? Lookup(r, r.bound_keys[4]) : nullptr;
  if (!color && !depth) {
    ++r.draws_no_target;
    return;
  }
  if (color && depth && (color->width != depth->width || color->height != depth->height)) depth = nullptr;
  const uint32_t depth_control = Reg(r, 0x2200);  // RB_DEPTHCONTROL
  if (depth && !(depth_control & 0x3)) depth = nullptr;  // ni stencil ni Z
  uint32_t color_mask = Reg(r, 0x2104) & 0xF;
  if (r.trail_mask && !color_mask) color_mask = 0xF;  // estelas de puntos: el juego la deja a cero
  if (color && ((!color_mask && depth) || no_ps)) color = nullptr;
  if (!color && !depth) return;

  rlap(0);
  // Clave del pipeline.
  const uint32_t blend = Reg(r, 0x2201), color_control = Reg(r, 0x2202);
  // Los rectángulos no se descartan por cara en la consola (y al ampliarlos el sentido depende de
  // qué vértice es la esquina): sin culling.
  const uint32_t mode = prim == 8 || prim == 1 ? (Reg(r, 0x2205) & ~3u) : Reg(r, 0x2205);
  const bool alpha_test = (color_control & 8) && (color_control & 7) != 7;
  uint32_t spec = 0;
  if (alpha_test) spec |= 2;
  spec &= vs->spec_constants_mask | (no_ps ? 0u : ps->spec_constants_mask);
  uint64_t key_words[24] = {vs->hash, no_ps ? 0 : ps->hash, uint64_t(prim) | (uint64_t(r.terrain_hd) << 8), blend, color_control & 0x10,
                            (mode & 0x7) | (uint64_t((color ? color : depth)->key.samples) << 8),
                            color ? uint64_t(color->format) : 0,
                            depth ? uint64_t(depth->format) : 0,
                            depth ? depth_control | ((depth_control & 1) ? uint64_t(Reg(r, 0x210D) & 0xFFFFFF) << 32 : 0) : 0,
                            color_mask | (uint64_t((Reg(r, 0x2204) >> 16) & 1) << 8), spec,
                            0};
  const bool uses_factor = color && [&] {
    for (const uint32_t shift : {0u, 8u, 16u, 24u})
      if (const uint32_t b = (blend >> shift) & 0x1F; b >= 12 && b <= 15) return true;
    return false;
  }();
  if (uses_factor) {
    key_words[11] = Reg(r, 0x2105) | uint64_t(Reg(r, 0x2106)) << 32;
    key_words[12] = Reg(r, 0x2107) | uint64_t(Reg(r, 0x2108)) << 32;
  }
  // Desplazamiento de polígonos: caras delanteras (bit 11) o traseras (bit 12).
  float offset_scale = 0, offset = 0;
  if (depth && (mode & 0x1800)) {
    const bool back = !(mode & 0x800) || (mode & 3) == 1;
    offset_scale = RegF(r, back ? 0x2382 : 0x2380) / 16.0f;
    offset = RegF(r, back ? 0x2383 : 0x2381);
    key_words[13] = std::bit_cast<uint32_t>(offset_scale) | uint64_t(std::bit_cast<uint32_t>(offset)) << 32;
  }
  const uint64_t key = XXH3_64bits(key_words, 14 * 8);
  auto& pipeline = r.pipelines[key];
  if (!pipeline) {
    const auto t0 = std::chrono::steady_clock::now();
    plume::RenderShader* vsm = GetModule(r, *vs);
    plume::RenderShader* psm = no_ps ? nullptr : GetModule(r, *ps);
    if (!vsm || (!psm && !no_ps)) {
      ++r.draws_no_pipeline;
      return;
    }
    pipeline = TakePrebuilt(key);
    if (!pipeline) pipeline = BuildPipeline(r.device.get(), r.layout.get(), key_words, vsm, psm);
    RecordPipeline(key, key_words);
    ++r.pipelines_created;
    r.pipeline_us += uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(
                                  std::chrono::steady_clock::now() - t0).count());
  }
  if (!pipeline) {
    ++r.draws_no_pipeline;
    return;
  }
  rlap(1);
  // Framebuffer de la combinación.
  const uint64_t fb_key = (uint64_t(color ? color->index + 1 : 0) << 32) | (depth ? depth->index + 1 : 0);
  auto& fb = r.framebuffers[fb_key];
  if (!fb) {
    const plume::RenderTexture* attachments[1] = {color ? color->texture.get() : nullptr};
    fb = r.device->createFramebuffer(plume::RenderFramebufferDesc(
        attachments, color ? 1 : 0, depth ? depth->texture.get() : nullptr));
    if (!fb) {
      ++r.draws_no_target;
      return;
    }
  }
  plume::RenderCommandList& list = r.List();
  if (color) {
    ModelWrite(r, *color);
    Transition(r, *color, plume::RenderTextureLayout::COLOR_WRITE);
  }
  if (depth) {
    ModelWrite(r, *depth);
    Transition(r, *depth, plume::RenderTextureLayout::DEPTH_WRITE);
  }
  // Solo si cambia: en plume, setFramebuffer cierra el render pass (los borrados lo anotan en
  // current_fb, y las barreras y copias lo cierran sin cambiar el destino).
  if (r.current_fb != fb.get()) {
    if (PassTimes()) PassMark(r, "draw " + Describe((color ? color : depth)->key) + (color && depth ? " +Z" : ""));
    list.setFramebuffer(fb.get());
    r.current_fb = fb.get();
  }
  const Image& target = color ? *color : *depth;
  rlap(2);
  // Viewport desde PA_CL_VPORT_* (el VS invierte Y con -fvk-invert-y) y a la escala de la imagen.
  const double scale = Scale();
  const float xs = RegF(r, 0x210F), xo = RegF(r, 0x2110), ys = RegF(r, 0x2111), yo = RegF(r, 0x2112),
              zs = RegF(r, 0x2113), zo = RegF(r, 0x2114);
  const float k = float(scale);
  // PA_SU_VTX_CNTL bit 0: 0 = centros de píxel en enteros (D3D9), medio píxel más que Vulkan.
  const float hp = (Reg(r, 0x2302) & 1) ? 0.0f : 0.5f;
  // Alias del tiling: el draw es de un bloque y va a su sitio en la superficie completa.
  float ax = 0, ay = 0;
  if (r.tiling && r.tile_count && r.alias_keys.count(target.key)) {
    const auto& t = r.tile_rects[r.alias_draws++ % r.tile_count];
    ax = float(t[0]);
    ay = float(t[1]) * float(target.key.height) / float(r.tile_height);
  }
  std::array<float, 6> vp = {(xo + ax - xs + hp) * k, (yo + ay + ys + hp) * k, 2 * xs * k, -2 * ys * k,
                                   std::clamp(zo, 0.0f, 1.0f), std::clamp(zo + zs, 0.0f, 1.0f)};
  // FSR 3.1: desplazamiento subpíxel de los draws de escena.
  // Solo las vistas de la cámara (1280x720 o su mitad, en proporción): con los mapas de sombras, los
  // reflejos o el entorno desplazados, la luz temblaba de un cuadro a otro.
  const bool scene_draw = prim != 8 && (depth_control & 2) && !((Reg(r, 0x2204) >> 16) & 1);
  const float share = float(target.width) / float(1280 * scale);
  const float view = std::abs(vp[2]) / std::max(1.0f, std::abs(vp[3]));
  const bool camera = scene_draw && (share > 0.49f && share < 1.01f) && target.height * 1.7f < target.width * 1.01f &&
                      std::abs(view - 16.0f / 9.0f) < 0.02f;
  // Cámara exacta (reescalado temporal): solo de los draws que van a la vista de la cámara; los mapas de entorno y
  // de sombras tienen sus propias cámaras.
  if (r.fsr_cam_pending) {
    // La interfaz (tras BeginHud) tiene su cámara fija: la escalera de cabeceo en 3D, por ejemplo.
    if (camera && !r.hud.valid) r.fsr.cameras.push_back(r.fsr_cam_vp);
    r.fsr_cam_pending = false;
  }
  if (r.jitter_on && scene_draw) {
    if (camera) {
      vp[0] += r.jitter_x * share;
      vp[1] += r.jitter_y * share;
    }
    if (r.jitter_seen.size() < 64 && r.jitter_seen.insert({target.width, target.height, uint32_t(vp[2]), uint32_t(std::abs(vp[3]))}).second)
      REXLOG_WARN("AC6 VK jitter: superficie {} ({}x{}), ventana {:.0f}x{:.0f}: {}", Describe(target.key), target.width,
                  target.height, vp[2], vp[3], camera ? "escena" : "sin desplazar");
  }
  // Pantalla ancha: las ventanas 2D (radar, recuadros) se recolocan como la interfaz.
  float shrink = 1.0f, shrink_center = 0.0f;
  if (const float f = g_replaces ? ac6::WidescreenViewportShrinkX() : 1.0f;
      f != 1.0f && !(depth_control & 2) && (vp[0] >= 8.0f || vp[1] >= 8.0f) && vp[2] >= 1.0f &&
      vp[2] < 1280.0f * k * 0.35f) {
    shrink = f;
    shrink_center = 640.0f * k;
    vp[0] = shrink_center + (vp[0] - shrink_center) * f;
    vp[2] *= f;
  }
  if (vp != r.current_viewport) {
    list.setViewports(plume::RenderViewport(vp[0], vp[1], vp[2], vp[3], vp[4], vp[5]));
    r.current_viewport = vp;
  }
  const uint32_t tl = Reg(r, 0x2081), br = Reg(r, 0x2082);
  auto sc = [&](uint32_t v, uint32_t limit) {
    return std::clamp<int32_t>(int32_t(std::lround(v * scale)), 0, int32_t(limit));
  };
  std::array<int32_t, 4> sr = {sc((tl & 0x7FFF) + uint32_t(ax), target.width),
                                     sc(((tl >> 16) & 0x7FFF) + uint32_t(ay), target.height),
                                     sc((br & 0x7FFF) + uint32_t(ax), target.width),
                                     sc(((br >> 16) & 0x7FFF) + uint32_t(ay), target.height)};
  if (shrink != 1.0f) {
    sr[0] = int32_t(shrink_center + (float(sr[0]) - shrink_center) * shrink);
    sr[2] = int32_t(shrink_center + (float(sr[2]) - shrink_center) * shrink + 0.5f);
  }
  if (sr != r.current_scissor) {
    list.setScissors(plume::RenderRect(sr[0], sr[1], sr[2], sr[3]));
    r.current_scissor = sr;
  }
  if (r.current_pipeline != pipeline.get()) {
    list.setPipeline(pipeline.get());
    r.current_pipeline = pipeline.get();
  }
  if (!r.sets_bound) {
    list.setGraphicsPipelineLayout(r.layout.get());
    for (uint32_t i = 0; i < 4; ++i) list.setGraphicsDescriptorSet(r.sets[i].get(), i);
    r.sets_bound = true;
  }
  const uint64_t push[3] = {r.draw_consts.vs, r.draw_consts.ps, r.draw_consts.shared};
  list.setGraphicsPushConstants(0, push, 0, sizeof(push));
  rlap(3);
  auto emit = [&] {
    if (rect_vertices) {
      list.drawInstanced(rect_vertices, 1, 0, 0);
    } else if (quad_index_count) {
      BindIndices(r, list, r.slots[r.slot].indices.get(), plume::RenderFormat::R32_UINT);
      list.drawIndexedInstanced(quad_index_count, 1, quad_index_offset / 4, c.flags && prim != 1 ? c.base_vertex : 0, 0);
    } else if (c.flags) {
      BindIndices(r, list, r.slots[r.slot].indices.get(),
                  r.draw_index_32 ? plume::RenderFormat::R32_UINT : plume::RenderFormat::R16_UINT);
      list.drawIndexedInstanced(c.b, 1, r.draw_index_offset / (r.draw_index_32 ? 4 : 2), c.base_vertex, 0);
    } else if (prim == 1) {
      list.drawInstanced(c.b * 6, 1, c.c * 6, 0);
    } else {
      list.drawInstanced(c.b, 1, c.c, 0);
    }
  };
  emit();
  if (rect_vertices) {
    ++r.rect_draws;
    // Depuración: en el cuadro de la traza, la imagen de destino justo después del rectángulo.
    if (r.trace && color && color->key.samples == 0 && !r.trace_dir.empty() && r.trace_seq < 200) {
      char n[96];
      std::snprintf(n, sizeof(n), "vk-paso-%03u-rect-%ux%u.bmp", r.trace_seq++, color->width, color->height);
      const auto u8 = (std::filesystem::u8path(r.trace_dir) / n).u8string();
      DumpImage(r, *color, std::string(u8.begin(), u8.end()));
    }
  }
  // Guarda el draw, con el mismo estado, para repetirlo en otro destino.
  auto later = [&](plume::RenderPipeline* other, const std::array<float, 6>& v, const std::array<int32_t, 4>& sc2,
                   const uint64_t* constants) {
    Renderer::PendingDraw d{other, v, sc2, {constants[0], constants[1], constants[2]},
                            nullptr, plume::RenderFormat::R32_UINT, 0, 0, 0};
    const plume::RenderBuffer* ring = r.slots[r.slot].indices.get();
    if (rect_vertices) {
      d.count = rect_vertices;
    } else if (quad_index_count) {
      d.indices = ring;
      d.count = quad_index_count;
      d.start = quad_index_offset / 4;
      d.base = c.flags && prim != 1 ? c.base_vertex : 0;
    } else if (c.flags) {
      d.indices = ring;
      d.format = r.draw_index_32 ? plume::RenderFormat::R32_UINT : plume::RenderFormat::R16_UINT;
      d.count = c.b;
      d.start = r.draw_index_offset / (r.draw_index_32 ? 4 : 2);
      d.base = c.base_vertex;
    } else if (prim == 1) {
      d.count = c.b * 6;
      d.start = c.c * 6;
    } else {
      d.count = c.b;
      d.start = c.c;
    }
    return d;
  };
  auto variant = [&](const uint64_t* kw, plume::RenderShader* pixel, bool save) -> plume::RenderPipeline* {
    const uint64_t k2 = XXH3_64bits(kw, 14 * 8);
    auto& p2 = r.pipelines[k2];
    if (!p2) {
      if (save) p2 = TakePrebuilt(k2);
      if (!p2) p2 = AsyncPipeline(r.device.get(), r.layout.get(), k2, kw, GetModule(r, *vs), pixel);
      if (save) RecordPipeline(k2, kw);
      if (p2) ++r.pipelines_created;
    }
    return p2.get();
  };
  if (r.fsr_frame && color) {
    const bool full = color->key.samples == 0 && color->key.pitch == 1280 && color->key.height == 720 &&
                      (color->format == plume::RenderFormat::R8G8B8A8_UNORM ||
                       color->format == plume::RenderFormat::R10G10B10A2_UNORM);
    const bool opaque = (blend & 0x1FFF) == 1 && (color_mask & 7) == 7;
    bool scene = false;
    if (full && prim == 8 && opaque && !no_ps && r.fsr_color[0])
      for (const auto& u : ps->textures)
        scene |= (r.state[kStateFetch + 6 * u.slot + 1] & 0x1FFFF000u) == r.fsr_color[0];
    if (scene) {
      BeginHud(r, *color);
    } else if (r.hud.valid && color == r.hud.image) {
      uint32_t hud_blend = 0;
      const char* why = nullptr;
      const bool z = (depth_control & 1) || ((depth_control & 2) && ((depth_control >> 4) & 7) != 7);
      if (r.hud.closed) {
        // Draws encima de la imagen ya resuelta (el fundido al empezar la misión): la capa sigue si no leen
        // ese resolve ni se borró la superficie. Si llega otro resolve, ese es el final; si no, valen el
        // anterior y la capa hasta él (PrepareFsr). El resolve ya vació los pendientes en la capa.
        bool reads_front = false;
        if (!no_ps)
          for (const auto& u : ps->textures)
            reads_front |= (r.state[kStateFetch + 6 * u.slot + 1] & 0x1FFFF000u) == r.hud.front;
        if (r.hud.cleared) why = "draw tras el resolve con borrado";
        else if (reads_front) why = "draw que lee el resolve";
        else {
          r.hud.closed = false;
          r.hud.reopened = r.hud.front;
        }
      }
      if (!why && depth && (z || (depth_control & 4))) why = "profundidad";
      else if (!why && !HudBlend(blend, hud_blend)) why = "mezcla";
      else if (!why && (color_mask & 7) != 7 && (color_mask & 7)) why = "máscara";
      if (why) {
        r.hud.valid = false;
        r.hud.why = why;
        r.hud.why_blend = blend;
        r.hud.why_depth = depth_control;
      } else if (color_mask & 7) {
        uint64_t kw[24];
        std::copy(std::begin(key_words), std::end(key_words), kw);
        kw[3] = hud_blend;
        kw[6] = uint64_t(plume::RenderFormat::R8G8B8A8_UNORM);
        kw[7] = kw[8] = kw[13] = 0;
        kw[9] = (key_words[9] & ~0xFull) | 0xF;
        if (plume::RenderPipeline* p2 = variant(kw, no_ps ? nullptr : GetModule(r, *ps), true)) {
          const float q = float(HudScale() / scale);
          const std::array<float, 6> v = {vp[0] * q, vp[1] * q, vp[2] * q, vp[3] * q, vp[4], vp[5]};
          const std::array<int32_t, 4> s2 = {int32_t(std::lround(sr[0] * q)), int32_t(std::lround(sr[1] * q)),
                                             std::min(int32_t(std::lround(sr[2] * q)), int32_t(r.hud.w)),
                                             std::min(int32_t(std::lround(sr[3] * q)), int32_t(r.hud.h))};
          r.hud.pending.push_back(later(p2, v, s2, push));
          ++r.hud.draws;
        } else {
          r.hud.valid = false;
        }
      }
    }
  }
  if (r.ids.draw && depth && target.width == uint32_t(std::lround(1280 * scale)) && r.ids.draws < 2048 &&
      PrepareIds(r) && target.height >= r.ids.h) {
    uint64_t kw[24];
    std::copy(std::begin(key_words), std::end(key_words), kw);
    kw[1] = 0x1D5;  // el píxel propio
    kw[3] = 0x00010001;
    kw[4] = kw[11] = kw[12] = kw[13] = 0;
    kw[5] = mode & 7;
    kw[6] = uint64_t(plume::RenderFormat::R32G32_FLOAT);
    kw[7] = uint64_t(plume::RenderFormat::D32_FLOAT);
    kw[8] = 0x66;  // Z invertida: escribe si es mayor o igual
    kw[9] = (key_words[9] & ~0xFull) | 0xF;
    if (plume::RenderPipeline* p2 = variant(kw, r.ids.ps.get(), false)) {
      r.ids.used = true;
      // Las piezas con la misma matriz comparten número.
      auto& number = r.ids.numbers[XXH3_64bits(r.ids.draw_matrix.data(), sizeof(r.ids.draw_matrix))];
      if (!number && r.fsr.objects.size() < 1023) {  // kMaxObjects de ac6_fsr.cpp
        r.fsr.objects.emplace_back(r.ids.draw_key, r.ids.draw_matrix);
        number = uint32_t(r.fsr.objects.size());
      }
      ++r.ids.draws;
      const uint64_t constants[3] = {push[0], number, push[2]};
      std::array<int32_t, 4> s2 = sr;
      s2[3] = std::min(s2[3], int32_t(r.ids.h));
      r.ids.pending.push_back(later(p2, vp, s2, constants));
    }
  }
  rlap(4);
  ++r.draws_done;
}

// Formato de Vulkan con el que llega un elemento de vértice: siempre en crudo (uint); el shader lo
// convierte (ac6Vertex) según el formato y el swizzle parcheados por D3D.
std::optional<plume::RenderFormat> VertexFormatOf(uint32_t format) {
  using F = plume::RenderFormat;
  switch (format) {
    case 6: case 7: case 16: case 17: case 25: case 31: case 33: case 36: return F::R32_UINT;
    case 26: case 32: case 34: case 37: return F::R32G32_UINT;
    case 35: case 38: return F::R32G32B32A32_UINT;
    case 57: return F::R32G32B32_UINT;
    default: return std::nullopt;
  }
}

// Copia con intercambio de bytes (endian de Xenos: 0 nada, 1 8in16, 2 8in32, 3 16in32).
void CopySwapped(uint8_t* dst, const uint8_t* src, size_t bytes, uint32_t endian) {
  switch (endian) {
    case 1:
      for (size_t i = 0; i + 2 <= bytes; i += 2) {
        uint16_t v;
        std::memcpy(&v, src + i, 2);
        v = uint16_t((v >> 8) | (v << 8));
        std::memcpy(dst + i, &v, 2);
      }
      break;
    case 2:
      for (size_t i = 0; i + 4 <= bytes; i += 4) {
        uint32_t v;
        std::memcpy(&v, src + i, 4);
        v = std::byteswap(v);
        std::memcpy(dst + i, &v, 4);
      }
      break;
    case 3:
      for (size_t i = 0; i + 4 <= bytes; i += 4) {
        uint32_t v;
        std::memcpy(&v, src + i, 4);
        v = (v >> 16) | (v << 16);
        std::memcpy(dst + i, &v, 4);
      }
      break;
    default:
      std::memcpy(dst, src, bytes);
  }
}

// Paso 12: búfer de vértices de una constante de fetch (cacheado entre cuadros).
// Copia en el anillo del cuadro; devuelve el desplazamiento o ~0u si no cabe.
uint32_t RingVertices(Renderer& r, const uint8_t* guest, uint32_t size, uint32_t endian, bool async) {
  FrameSlot& fs = r.slots[r.slot];
  const uint32_t at = (fs.vertices_used + 255) & ~255u;
  if (!fs.vertices_map || size > kVertexRingMax || at + uint64_t(size) > kVertexRing) {
    ++r.vb_ring_overflows;
    return ~0u;
  }
  if (async && r.copy_vertices_async) r.copier.Push({fs.vertices_map + at, guest, size, endian});
  else CopySwapped(fs.vertices_map + at, guest, size, endian);
  fs.vertices_used = at + size;
  r.vb_ring_bytes += size;
  return at;
}

// Paso 12: vértices de una constante de fetch [address, address + size). `used_fn` da los bytes
// desde `address` que lee el draw (0: no se sabe, todo); solo se llama si hace falta, porque
// recorre los índices.
VertexSlice GetVertexBuffer(Renderer& r, uint32_t address, uint32_t size, uint32_t endian,
                            const std::function<std::pair<uint32_t, uint32_t>(bool)>& used_fn) {
  const uint8_t* pbase = g_memory->physical_membase();
  const uint32_t end = address + size;
  const uint64_t key = (uint64_t(end) << 2) | endian;
  VertexBuffer& vb = r.vertex_buffers[key];
  vb.used_frame = r.frame_number;
  if (vb.start_frame != r.frame_number) {
    vb.start_frame = r.frame_number;
    vb.starts_in_frame = 0;
  }
  if (vb.starts_in_frame == 0 || vb.last_start != address) {
    ++vb.starts_in_frame;
    vb.last_start = address;
    if (vb.starts_in_frame >= 3) vb.streaming = vb.many_starts = true;
  }
  const bool grew = vb.buffer && address < vb.base;
  if (!vb.buffer || grew) vb.base = vb.buffer ? std::min(vb.base, address) : address;
  const uint32_t region = end - vb.base;
  const uint32_t offset = address - vb.base;
  const uint8_t* guest = pbase + vb.base;

  // Búfer dinámico (el juego lo rellena durante el cuadro): en cada draw, solo lo que lee.
  if (vb.streaming) {
    auto [from, to] = used_fn(vb.many_starts);
    to = to ? std::min(to, size) : size;
    from = std::min(from, to);
    FrameSlot& fs = r.slots[r.slot];
    if (vb.ring_frame == r.frame_number && vb.last_from == from && vb.last_to == to && vb.ring_hash == address &&
        (vb.last_draw == r.state_draws || to - from > 65536))
      return {fs.vertices.get(), vb.ring_offset, to, int64_t(from)};
    const uint32_t at = RingVertices(r, pbase + address + from, to - from, endian, true);
    if (at != ~0u) {
      vb.ring_frame = r.frame_number;
      vb.ring_hash = address;
      vb.ring_offset = at;
      vb.last_from = from;
      vb.last_to = to;
      vb.last_draw = r.state_draws;
      auto& top = r.ring_by_key[key];
      top.first += to - from;
      ++top.second;
      return {fs.vertices.get(), at, to, int64_t(from)};
    }
  }

  // Estático o poco cambiante: búfer persistente comprobado con XXH3 (los pequeños en cada uso;
  // los grandes, una vez por cuadro).
  if (vb.buffer && !grew && vb.checked_frame == r.frame_number && region > (64u << 10))
    return {vb.buffer.get(), offset, size};
  // Grandes y estables desde hace 2 s: entero uno de cada 4 cuadros; los demás, 3 trozos de 1 KB.
  uint64_t sample = 0;
  if (region > (32u << 10)) {
    sample = SampleHash(guest, region);
    if (vb.buffer && !grew && !vb.recheck && vb.sample == sample && r.frame_number - vb.changed_frame > 120) {
      // Con el modo rendimiento, 1 de cada 16 tras un minuto sin cambios (17/12/2026).
      const uint64_t every = r.frame_number - vb.changed_frame > 3600 && REXCVAR_GET(ac6_performance_mode) ? 15 : 3;
      if (((key ^ (key >> 12) ^ r.frame_number) & every) == 0)
        r.checker.Push({key, guest, nullptr, region, 0, vb.hash, true});
      vb.checked_frame = r.frame_number;
      return {vb.buffer.get(), offset, size};
    }
  }
  const auto t0 = std::chrono::steady_clock::now();
  const uint64_t hash = XXH3_64bits(guest, region);
  vb.sample = sample;
  vb.recheck = false;
  if (hash != vb.hash) vb.changed_frame = r.frame_number;
  r.vb_hash_us += uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(
                               std::chrono::steady_clock::now() - t0).count());
  r.vb_hashed_bytes += region;
  vb.checked_frame = r.frame_number;
  if (vb.buffer && !grew && vb.hash == hash) return {vb.buffer.get(), offset, size};
  if (vb.buffer && !grew) vb.streaming = true;  // cambia: desde ahora, por draw
  // Ya existía y cambió: el contenido nuevo va al anillo del cuadro (sin crear búferes).
  if (vb.buffer && !grew) {
    FrameSlot& fs = r.slots[r.slot];
    if (vb.dyn_frame == r.frame_number && vb.dyn_hash == hash)
      return {fs.vertices.get(), uint64_t(vb.dyn_offset) + offset, size};
    const uint32_t at = RingVertices(r, guest, region, endian, true);
    if (at != ~0u) {
      vb.dyn_frame = r.frame_number;
      vb.dyn_hash = hash;
      vb.dyn_offset = at;
      auto& top = r.ring_by_key[key];
      top.first += region;
      ++top.second;
      return {fs.vertices.get(), uint64_t(at) + offset, size};
    }
  }
  if (vb.buffer) r.retired.push_back({std::move(vb.buffer), r.frame_number});
  {
    auto desc = plume::RenderBufferDesc::UploadBuffer(region, plume::RenderBufferFlag::VERTEX | plume::RenderBufferFlag::DEVICE_ADDRESSABLE);
    // Con Resizable BAR, en la memoria de la tarjeta: la GPU los lee en cada draw sin cruzar el PCIe.
    if (r.gpu_upload) {
      desc.heapType = plume::RenderHeapType::GPU_UPLOAD;
      vb.buffer = r.device->createBuffer(desc);
      if (vb.buffer && !vb.buffer->map()) vb.buffer.reset();
      else if (vb.buffer) vb.buffer->unmap();
      desc.heapType = plume::RenderHeapType::UPLOAD;
    }
    if (!vb.buffer && r.vertex_pool) {
      vb.buffer = r.vertex_pool->createBuffer(desc);
      if (vb.buffer && !static_cast<plume::VulkanBuffer*>(vb.buffer.get())->vk) vb.buffer.reset();
    }
    if (!vb.buffer) vb.buffer = r.device->createBuffer(desc);
  }
  if (!vb.buffer) return {};
  auto* dst = static_cast<uint8_t*>(vb.buffer->map());
  if (!dst) return {};
  CopySwapped(dst, guest, region, endian);
  vb.buffer->unmap();
  vb.hash = hash;
  vb.size = region;
  r.vb_uploaded_bytes += region;
  ++r.vb_created;
  return {vb.buffer.get(), offset, size};
}

// Vértices que lee un draw: [primero, último + 1); {0, 0} si no se sabe.
std::pair<uint32_t, uint32_t> NeededVertices(Renderer& r, const Cmd& c) {
  if (!c.flags) return {c.c, c.c + c.b};
  const uint32_t object = r.state[kStateIndexBuffer];
  const uint32_t address = r.state[kStateIndexAddress];
  if (!object || !address) return {0, 0};
  const bool i32 = r.state[kStateIndex32] != 0;
  const uint32_t isize = i32 ? 4 : 2;
  const uint64_t first = uint64_t(address) + uint64_t(c.c) * isize, bytes = uint64_t(c.b) * isize;
  if (first + bytes > kPhysicalMemorySize) return {0, 0};
  const uint8_t* p = g_memory->physical_membase() + first;
  uint32_t top = 0, low = ~0u;
  if (i32) {
    for (uint32_t i = 0; i < c.b; ++i) {
      const uint32_t v = rex::memory::load_and_swap<uint32_t>(p + 4 * i) & 0x00FFFFFFu;
      if (v != 0x00FFFFFFu) top = std::max(top, v), low = std::min(low, v);
    }
  } else {
    for (uint32_t i = 0; i < c.b; ++i) {
      const uint16_t v = rex::memory::load_and_swap<uint16_t>(p + 2 * i);
      if (v != 0xFFFF) top = std::max<uint32_t>(top, v), low = std::min<uint32_t>(low, v);
    }
  }
  if (low == ~0u) return {0, 0};
  return {uint32_t(std::max<int64_t>(0, int64_t(low) + int32_t(c.base_vertex))),
          uint32_t(std::max<int64_t>(0, int64_t(top) + 1 + int32_t(c.base_vertex)))};
}
// Paso 12: vértices e índices del draw. Deja r.draw_bindings, r.draw_attributes y el índice.
void PrepareVertices(Renderer& r, const Cmd& c) {
  r.draw_vertices_ok = false;
  r.draw_bindings.clear();
  r.draw_attributes.clear();
  const auto vs = FindShader(r, r.state[kStateVertexShader]);
  if (!vs || !vs->ok) {
    ++r.draws_no_vs;
    return;
  }
  // Microcódigo físico del VS enlazado: D3D parchea en él formato, offset y zancada de cada vfetch
  // según la declaración de vértices vigente (lo traducido trae los del contenedor, a 0).
  const uint32_t object = r.state[kStateVertexShader];
  // Como XenosRecomp: el programa empieza en physicalOffset (primera palabra de la tabla Shader
  // del contenedor, cuyo offset está en +24 de la cabecera).
  const uint32_t header = object + native::kVsHeader;
  const uint32_t shader_table = header + G32(header + 24);
  const uint32_t code_offset = G32(shader_table);
  const uint32_t code =
      G32(object + native::kVsLiteralBase) + code_offset;
  const uint32_t physical_size = G32(header + 8);
  const uint32_t code_size = physical_size > code_offset ? physical_size - code_offset : 0;
  auto word = [&](uint32_t instr, uint32_t w) -> uint32_t {
    if (!r.vs_code.empty()) {
      const size_t k = size_t(instr) * 3 + w;
      return k < r.vs_code.size() ? Swap32(r.vs_code[k]) : 0;
    }
    return G32(code + instr * 12 + w * 4);
  };
  // D3D puede haber reordenado las vfetch (p. ej. la piel de las cinemáticas, con dos flujos de
  // vértices): cada una se busca por el registro que escribe.
  std::array<uint32_t, 32> placed{};
  bool moved = false;
  const size_t fetch_count = std::min(vs->fetches.size(), placed.size());
  for (size_t k = 0; k < fetch_count; ++k) {
    placed[k] = vs->fetches[k];
    if (k >= vs->fetch_dst.size() || (vs->fetches[k] + 1) * 12 > code_size) continue;
    auto dst = [&](uint32_t a) { return shaders::FetchDestination(word(a, 0), word(a, 1)); };
    if (dst(placed[k]) == vs->fetch_dst[k]) continue;
    for (uint32_t a : vs->fetches)
      if ((a + 1) * 12 <= code_size && dst(a) == vs->fetch_dst[k]) {
        placed[k] = a;
        moved = true;
        break;
      }
  }
  // Formato, signo, exponente y swizzle de cada vfetch (g_VertexInfo).
  std::array<uint32_t, 32> vertex_info{};
  for (size_t k = 0; k < fetch_count; ++k) {
    if ((placed[k] + 1) * 12 > code_size) continue;
    const uint32_t i1 = word(placed[k], 1);
    if (!((i1 >> 16) & 63)) continue;  // sin parchear: ceros
    vertex_info[k] = (i1 & 0xFFF) | (((i1 >> 16) & 63) << 12) | (((i1 >> 12) & 1) << 18) |
                     ((((i1 >> 13) & 1) ^ 1) << 19) | (((i1 >> 24) & 63) << 20);
  }
  if (vertex_info != r.vertex_info) {
    r.vertex_info = vertex_info;
    r.shared_dirty = true;
  }
  std::array<int32_t, 96> slot_binding;
  slot_binding.fill(-1);
  // Constantes de fetch que algún vfetch lee con un índice calculado: no se sabe qué vértices usa.
  uint32_t indirect_slots[3] = {};
  if (code)
    for (const shaders::VertexInput& in : vs->inputs)
      if (in.is_uint && (in.fetch_instr + 1) * 12 <= code_size) {
        const uint32_t f0 = word(in.fetch_instr, 0);
        const uint32_t slot = ((f0 >> 20) & 31) * 3 + ((f0 >> 25) & 3);
        if (slot < 96) indirect_slots[slot / 32] |= 1u << (slot % 32);
      }
  std::optional<std::pair<uint32_t, uint32_t>> needed_cache;  // solo si hace falta
  auto needed = [&]() {
    if (!needed_cache) needed_cache = NeededVertices(r, c);
    return *needed_cache;
  };
  for (shaders::VertexInput in : vs->inputs) {
    if (!code || (std::max(in.instr, in.fetch_instr) + 1) * 12 > code_size ||
        uint64_t(code) + code_size > 0xFFFFFFFFull) {
      static int s_logged_code = 0;
      if (s_logged_code++ < 6)
        REXLOG_WARN("AC6 VK vértices: microcódigo fuera de rango: VS 0x{:08X}, código 0x{:08X} "
                    "({} B), instr {}/{}", object, code, code_size, in.instr, in.fetch_instr);
      ++r.draws_bad_fetch;
      return;
    }
    {
      if (moved && in.location < fetch_count && placed[in.location] != in.instr) {
        // La completa (ranura y zancada) es la última sin el bit de vfetch abreviada hasta ella.
        in.instr = in.fetch_instr = placed[in.location];
        if (word(in.instr, 1) >> 30 & 1) {
          uint32_t full = 0;
          bool found = false;
          for (uint32_t a : vs->fetches)
            if (a < in.instr && (!found || a > full) && (a + 1) * 12 <= code_size && !((word(a, 1) >> 30) & 1)) {
              full = a;
              found = true;
            }
          if (found) in.fetch_instr = full;
        }
      }
      // Palabras de la vfetch (ver VertexFetchInstruction en XenosRecomp/shader_code.h).
      const uint32_t f0 = word(in.fetch_instr, 0), f2 = word(in.fetch_instr, 2);
      const uint32_t i1 = word(in.instr, 1), i2 = word(in.instr, 2);
      in.fetch_slot = ((f0 >> 20) & 31) * 3 + ((f0 >> 25) & 3);
      in.stride = f2 & 0xFF;
      in.offset = uint32_t(int32_t(i2 << 1) >> 9);
      in.format = (i1 >> 16) & 63;
      in.is_signed = (i1 >> 12) & 1;
      in.is_normalized = !((i1 >> 13) & 1);
    }
    if (in.format == 0) {
      // D3D no parcheó esta vfetch (la declaración no tiene ese elemento): ceros, como un
      // elemento ausente en D3D9.
      ++r.unpatched_inputs;
      continue;
    }
    if (in.fetch_slot >= 96) {
      ++r.draws_bad_fetch;
      return;
    }
    if (slot_binding[in.fetch_slot] < 0) {
      const uint32_t w0 = r.state[kStateFetch + 2 * in.fetch_slot];
      const uint32_t w1 = r.state[kStateFetch + 2 * in.fetch_slot + 1];
      const uint32_t address = w0 & 0xFFFFFFFCu, size = ((w1 >> 2) & 0xFFFFFFu) * 4,
                     endian = w1 & 3;
      static int s_logged = 0;
      if (((w0 & 3) != 3 || !size) && s_logged < 8) {
        ++s_logged;
        REXLOG_WARN("AC6 VK vértices: fetch no válida en ranura {} (w0 0x{:08X} w1 0x{:08X}), "
                    "instr {}/{}, formato {}, offset {}, zancada {}, código 0x{:08X} ({} B)",
                    in.fetch_slot, w0, w1, in.instr, in.fetch_instr, in.format, in.offset,
                    in.stride, code, code_size);
      }
      if (r.marker_quads && in.stride && address < kPhysicalMemorySize) {
        // Marcadores de objetivos: se estrecha cada elemento, sin mover su centro.
        r.marker_quads = false;
        const uint32_t step = in.stride * 4, isize = r.state[kStateIndex32] ? 4 : 2;
        const int64_t at = int64_t(address) + (c.flags ? int64_t(c.base_vertex) : int64_t(c.c)) * step;
        const uint64_t index_at = uint64_t(r.state[kStateIndexAddress]) + uint64_t(c.c) * isize;
        r.copier.Wait();  // cambia memoria del juego que puede haber copias pendientes de leer
        if (at >= 0 && at < kPhysicalMemorySize && (!c.flags || index_at + c.b * isize <= kPhysicalMemorySize))
          ac6::WidescreenShrinkMarkerQuads(g_memory->physical_membase() + at, step, 0,
                                           c.flags ? g_memory->physical_membase() + index_at : nullptr, isize == 4,
                                           c.b, address);
      }
      if (!r.inline_data.empty()) {
        const uint32_t bytes = uint32_t(r.inline_data.size() * 4);
        const uint32_t at = RingVertices(r, reinterpret_cast<const uint8_t*>(r.inline_data.data()), bytes, 2);
        if (at == ~0u) {
          ++r.draws_bad_fetch;
          return;
        }
        slot_binding[in.fetch_slot] = int32_t(r.draw_bindings.size());
        r.draw_bindings.push_back({r.slots[r.slot].vertices.get(), in.stride * 4, at, bytes, 0, 0, 2});
      } else if ((w0 & 3) != 3 || !size || uint64_t(address) + size > kPhysicalMemorySize) {
        ++r.draws_bad_fetch;
        return;
      }
      const uint32_t stride_bytes = in.stride * 4;
      if (slot_binding[in.fetch_slot] < 0) {
      const VertexSlice slice = GetVertexBuffer(r, address, size, endian, [&](bool many_starts) -> std::pair<uint32_t, uint32_t> {
        const auto [first, last] = needed();
        // Con índice calculado puede leer cualquier elemento de una reserva fija (p. ej. las estelas
        // empiezan en VertexStartNumber): se copia entera una vez por cuadro. En los anillos dinámicos
        // del juego (muchos comienzos por cuadro) son instancias (índice / N): no pasan del último.
        const bool indirect = indirect_slots[in.fetch_slot / 32] & (1u << (in.fetch_slot % 32));
        if (indirect && !many_starts) return {0u, size};
        const uint64_t from = indirect ? 0 : uint64_t(first) * stride_bytes, to = std::max<uint64_t>(uint64_t(last) * stride_bytes, indirect ? 16384 : 0);
        return {uint32_t(std::min<uint64_t>(from, size)), uint32_t(std::min<uint64_t>(to, size))};
      });
      if (!slice.buffer) {
        ++r.draws_bad_fetch;
        return;
      }
      slot_binding[in.fetch_slot] = int32_t(r.draw_bindings.size());
      r.draw_bindings.push_back({slice.buffer, in.stride * 4, slice.offset, slice.size, slice.shift, address, endian});
      }
    }
    const auto format = VertexFormatOf(in.format);
    if (!format) {
      static std::unordered_set<uint32_t> s_formats;
      if (s_formats.size() < 32 && s_formats.insert(in.format | (in.is_uint << 8) | (in.usage << 16)).second)
        REXLOG_WARN("AC6 VK vértices: formato {} sin soportar (uint4 {}, uso {}, con signo {}, "
                    "normalizado {})", in.format, in.is_uint, in.usage, in.is_signed, in.is_normalized);
      ++r.draws_bad_format;
      return;
    }
    r.draw_attributes.push_back({in.location, uint32_t(slot_binding[in.fetch_slot]), in.offset * 4, *format, in.usage, in.format});
  }
  if (c.flags) {
    const uint32_t object = r.state[kStateIndexBuffer];
    const uint32_t address = r.state[kStateIndexAddress];
    if (!object || !address) {
      ++r.draws_bad_fetch;
      return;
    }
    r.draw_index_32 = r.state[kStateIndex32] != 0;
    const uint32_t isize = r.draw_index_32 ? 4 : 2;
    const uint64_t first = uint64_t(address) + uint64_t(c.c) * isize, bytes = uint64_t(c.b) * isize;
    FrameSlot& s = r.slots[r.slot];
    const uint32_t at = (s.indices_used + 3) & ~3u;
    if (first + bytes > kPhysicalMemorySize || !s.indices_map || at + bytes > kIndexRing) {
      ++r.index_overflows;
      return;
    }
    r.draw_index_guest = first;
    CopySwapped(s.indices_map + at, g_memory->physical_membase() + first, size_t(bytes),
                r.draw_index_32 ? 2 : 1);
    // Índices de 24 bits y reinicio de tiras (VGT_MULTI_PRIM_IB_RESET_INDX, PA_SU_SC_MODE_CNTL 21).
    const bool restart = (Reg(r, 0x2205) >> 21) & 1;
    if (r.draw_index_32) {
      const uint32_t reset = Reg(r, 0x2103) & 0xFFFFFFu;
      auto* out = reinterpret_cast<uint32_t*>(s.indices_map + at);
      const uint8_t* src = g_memory->physical_membase() + first;
      for (uint32_t i = 0; i < c.b; ++i) {
        const uint32_t v = rex::memory::load_and_swap<uint32_t>(src + 4 * i) & 0xFFFFFFu;
        out[i] = restart && v == reset ? 0xFFFFFFFFu : v;
      }
    }
    s.indices_used = at + uint32_t(bytes);
    r.draw_index_offset = at;
    r.ib_bytes += bytes;
  }
  r.rect_vertices = 0;
  if (c.a == 8) {
    r.rect_vertices = ExpandRects(r, c);
    if (!r.rect_vertices) return;
  }
  // Tabla de vfetch para el shader.
  std::array<uint32_t, 4 * 32> table{};
  uint32_t count = 0;
  for (const VertexAttribute& a : r.draw_attributes) {
    if (a.location >= 32) continue;
    const VertexBinding& b = r.draw_bindings[a.binding];
    const uint64_t address = b.buffer->getDeviceAddress() + b.offset - uint64_t(b.shift);
    uint32_t* w = &table[a.location * 4];
    w[0] = uint32_t(address);
    w[1] = uint32_t(address >> 32);
    w[2] = uint32_t(b.size);
    w[3] = ((b.stride / 4) << 24) | ((a.offset / 4) & 0xFFFFFF);
    count = std::max(count, a.location + 1);
  }
  if (count > r.vertex_fetches || std::memcmp(table.data(), r.vertex_fetch.data(), sizeof(table)) != 0) {
    r.vertex_fetch = table;
    r.shared_dirty = true;
  }
  r.vertex_fetches = count;
  r.draw_vertices_ok = true;
  ++r.draws_vertices_ok;
}

// Paso 11: reserva en el anillo del cuadro (alineado); 0 si no cabe.
uint64_t RingAlloc(Renderer& r, uint32_t bytes, uint8_t*& out) {
  FrameSlot& s = r.slots[r.slot];
  const uint32_t at = (s.consts_used + kConstAlign - 1) & ~(kConstAlign - 1);
  if (!s.consts_map || at + bytes > kConstRing) {
    ++r.ring_overflows;
    return 0;
  }
  s.consts_used = at + bytes;
  out = s.consts_map + at;
  r.const_bytes += bytes;
  return s.consts_addr + at;
}

// Paso 11: sube las constantes que cambiaron y deja sus direcciones en r.draw_consts.
void UploadConstants(Renderer& r) {
  if (!r.recording) return;
  uint8_t* p = nullptr;
  if (r.alu_dirty && r.have_consts) {
    // Cada mitad solo si cambió desde la última subida del cuadro (o al empezarlo).
    // (se compara con una copia en la CPU: leer la memoria de subida es lento).
    const auto changed = [&](uint64_t addr, const uint32_t* last, uint32_t word, uint32_t bytes) {
      return !addr || std::memcmp(last, &r.consts[word], bytes) != 0;
    };
    if (changed(r.draw_consts.vs, r.last_vs.data(), 0, kVsConstBytes))
      if (const uint64_t a = RingAlloc(r, kVsConstBytes, p)) {
        std::memcpy(p, &r.consts[0], kVsConstBytes);  // VS: registros 0x4000-0x43FF
        std::memcpy(r.last_vs.data(), &r.consts[0], kVsConstBytes);
        r.draw_consts.vs = a;
      }
    if (changed(r.draw_consts.ps, r.last_ps.data(), 1024, kPsConstBytes))
      if (const uint64_t a = RingAlloc(r, kPsConstBytes, p)) {
        std::memcpy(p, &r.consts[1024], kPsConstBytes);  // PS: desde 0x4400
        std::memcpy(r.last_ps.data(), &r.consts[1024], kPsConstBytes);
        r.draw_consts.ps = a;
      }
    r.alu_dirty = false;
  }
  if (r.shared_dirty) {
    if (const uint64_t a = RingAlloc(r, kSharedBytes, p)) {
      std::memset(p, 0, kSharedBytes);
      // Paso 13: índices de textura (2D, 3D y cubo, 32 ranuras cada uno) y de sampler.
      std::memcpy(p, r.draw_tex.data(), sizeof(r.draw_tex));
      r.last_tex = r.draw_tex;
      // XenosRecomp: bit i = bool i del VS, bit 16 + i = bool i del PS (bools 0-127 del VS en
      // las palabras 0-3 y del PS, 128-255, en las 4-7).
      const uint32_t booleans = (r.bool_loop[0] & 0xFFFFu) | ((r.bool_loop[4] & 0xFFFFu) << 16);
      std::memcpy(p + 512, &booleans, 4);
      std::memcpy(p + 528, &r.alpha_ref, 4);
      std::memcpy(p + 532, &r.alpha_func, 4);
      std::memcpy(p + 536, &r.color_scale, 4);
      std::memcpy(p + 544, r.texture_info.data(), 128);
      std::memcpy(p + 672, r.vertex_info.data(), 128);
      std::memcpy(p + 1312, r.point.data(), 24);
      const float scale = float(Scale());
      std::memcpy(p + 1336, &scale, 4);
      std::memcpy(p + 800, r.vertex_fetch.data(), r.vertex_fetches * 16);
      // +516 g_SwappedTexcoords, +520 g_HalfPixelOffset, +528 g_AlphaThreshold: pasos 13-14.
      r.draw_consts.shared = a;
      ++r.shared_uploads;
    }
    r.shared_dirty = false;
  }
}

// Terreno a densidad completa (ac6_terrain_hd): tabla de anillo propia en la
// constante de fetch 95 y 8 triángulos por abanico de 10 índices.
uint32_t TerrainRing() {
  static uint32_t s_phys = 0;
  if (s_phys || !g_memory) return s_phys == UINT32_MAX ? 0 : s_phys;
  static const uint16_t kPatchBase[4][2] = {{0, 0}, {2, 0}, {0, 2}, {2, 2}};
  uint16_t entries[80] = {};
  for (uint32_t f = 0; f < 4; ++f)
    for (uint32_t k = 0; k < 9; ++k) {
      const uint32_t slot = (10 * f + 1 + k) % 40;
      entries[slot * 2] = uint16_t(kPatchBase[f][0] + k / 3);
      entries[slot * 2 + 1] = uint16_t(kPatchBase[f][1] + k % 3);
    }
  const uint32_t at = g_memory->SystemHeapAlloc(sizeof(entries), 256, rex::memory::kSystemHeapPhysical);
  s_phys = at ? g_memory->GetPhysicalAddress(at) : UINT32_MAX;
  if (s_phys == UINT32_MAX) {
    REXLOG_ERROR("AC6 VK: sin memoria para el anillo del terreno HD");
    return 0;
  }
  uint32_t words[40];
  std::memcpy(words, entries, sizeof(words));
  auto* out = g_memory->TranslateVirtual<uint32_t*>(at);
  for (uint32_t i = 0; i < 40; ++i) out[i] = Swap32(words[i]);
  return s_phys;
}  // huella del microcódigo, ya parcheado

// Microcódigo del VS enlazado (para los arreglos que lo reconocen por su huella).
uint64_t VsCodeHash(Renderer& r) {
  const uint32_t object = r.state[kStateVertexShader];
  if (!object) return 0;
  const uint32_t header = object + native::kVsHeader, table = header + G32(header + 24);
  const uint32_t code = G32(object + native::kVsLiteralBase) + G32(table), bytes = G32(table + 4);
  if (bytes > 0x8000) return 0;
  if (!r.vs_code.empty()) return XXH3_64bits(r.vs_code.data(), std::min<size_t>(bytes, r.vs_code.size() * 4));
  static std::vector<uint32_t> w;
  w.resize(bytes / 4);
  for (size_t i = 0; i < w.size(); ++i) w[i] = Swap32(G32(code + uint32_t(i) * 4));
  return XXH3_64bits(w.data(), w.size() * 4);
}

// FSR 3.1: fuentes del cuadro (profundidad de escena e imagen sin HUD) antes de presentar.
// Graba los draws guardados en el destino ya enlazado.
void ReplayPending(Renderer& r, std::vector<Renderer::PendingDraw>& draws, plume::RenderFramebuffer* fb) {
  plume::RenderCommandList& list = r.List();
  list.setGraphicsPipelineLayout(r.layout.get());
  for (uint32_t i = 0; i < 4; ++i) list.setGraphicsDescriptorSet(r.sets[i].get(), i);
  const plume::RenderPipeline* last = nullptr;
  for (size_t k = 0; k < draws.size(); ++k) {
    const auto& d = draws[k];
    const auto& v = d.viewport;
    if (!k || v != draws[k - 1].viewport) list.setViewports(plume::RenderViewport(v[0], v[1], v[2], v[3], v[4], v[5]));
    if (!k || d.scissor != draws[k - 1].scissor)
      list.setScissors(plume::RenderRect(d.scissor[0], d.scissor[1], d.scissor[2], d.scissor[3]));
    if (last != d.pipeline) list.setPipeline(d.pipeline);
    last = d.pipeline;
    list.setGraphicsPushConstants(0, d.constants, 0, sizeof(d.constants));
    if (d.indices) {
      BindIndices(r, list, d.indices, d.format);
      list.drawIndexedInstanced(d.count, 1, d.start, d.base, 0);
    } else {
      list.drawInstanced(d.count, 1, d.start, 0);
    }
  }
  draws.clear();
  r.sets_bound = true;
  r.current_fb = fb;
  r.current_pipeline = last;
  r.current_viewport.fill(-1.0f);
  r.current_scissor.fill(-1);
}

// Interfaz aparte: antes de cada resolve (una textura que lea podría cambiar) y al acabar el cuadro.
void FlushHud(Renderer& r) {
  if (r.hud.pending.empty()) return;
  if (!r.hud.fb || !r.hud.valid) {
    r.hud.pending.clear();
    return;
  }
  if (PassTimes()) PassMark(r, "interfaz aparte");
  r.List().setFramebuffer(r.hud.fb.get());
  ReplayPending(r, r.hud.pending, r.hud.fb.get());
}

// Objetos que se mueven (número y profundidad).
void FlushIds(Renderer& r) {
  auto& o = r.ids;
  if (o.pending.empty()) return;
  plume::RenderCommandList& list = r.List();
  list.barriers(plume::RenderBarrierStage::GRAPHICS,
                plume::RenderTextureBarrier(o.color.get(), plume::RenderTextureLayout::COLOR_WRITE));
  list.barriers(plume::RenderBarrierStage::GRAPHICS,
                plume::RenderTextureBarrier(o.depth.get(), plume::RenderTextureLayout::DEPTH_WRITE));
  if (PassTimes()) PassMark(r, "objetos");
  list.setFramebuffer(o.fb.get());
  list.clearColor(0, plume::RenderColor(0.0f, 0.0f, 0.0f, 0.0f));
  list.clearDepthStencil(true, false, 0.0f, 0);
  ReplayPending(r, o.pending, o.fb.get());
}

void PrepareFsr(Renderer& r, uint32_t front, uint32_t width, uint32_t height) {
  if (PassTimes()) PassMark(r, "preparar FSR");
  // Reabierta y sin otro resolve: se presenta el anterior; lo dibujado después no llegó a la imagen.
  if (r.hud.reopened && !r.hud.closed && r.hud.reopened == front) {
    r.hud.pending.clear();
    r.hud.closed = true;
    r.hud.front = front;
  }
  FlushHud(r);
  FlushIds(r);
  r.fsr.wanted = g_replaces && rex::graphics::ac6fsr::Active();
  r.fsr.depth = r.fsr.prehud = nullptr;
  if (!r.fsr.wanted) return;
  r.fsr.width = width;
  r.fsr.height = height;
  r.fsr.jitter_x = r.jitter_on ? r.jitter_x : 0.0f;
  r.fsr.jitter_y = r.jitter_on ? r.jitter_y : 0.0f;
  auto find = [&](uint32_t base) -> plume::RenderTexture* {
    const auto it = base ? r.resolved.find(base) : r.resolved.end();
    return it != r.resolved.end() && it->second.texture && it->second.width == width && it->second.height == height
               ? it->second.texture.get() : nullptr;
  };
  r.fsr.depth = find(r.fsr_depth);
  r.fsr.prehud = find(r.fsr_color[0] != front ? r.fsr_color[0] : r.fsr_color[1]);
  r.fsr.hud = nullptr;
  auto& h = r.hud;
  const uint32_t reopened = h.reopened;
  if (h.valid && h.image && h.closed && h.front == front && h.scene_w == width && h.scene_h == height) {
    static uint32_t reopened_logs = 0;
    if (reopened && reopened_logs++ < 4)
      REXLOG_INFO("AC6 VK interfaz aparte: draws tras el resolve {:08X}, presentado {:08X} ({})", reopened, front,
                  reopened == front ? "sin otro resolve" : "con otro resolve");
    r.fsr.prehud = h.scene.get();
    r.fsr.ten_bits = h.scene_format == plume::RenderFormat::R10G10B10A2_UNORM;
    r.fsr.hud = h.layer.get();
    r.fsr.hud_width = h.w;
    r.fsr.hud_height = h.h;
    r.List().barriers(plume::RenderBarrierStage::GRAPHICS,
                      plume::RenderTextureBarrier(h.layer.get(), plume::RenderTextureLayout::SHADER_READ));
  }
  if (!r.fsr.hud && h.image && h.why && h.failed_logs++ < 8)
    REXLOG_WARN("AC6 VK interfaz aparte: cuadro descartado ({}): mezcla {:08X}, z {:08X}", h.why, h.why_blend,
                h.why_depth);
  h.why = nullptr;
  h.image = nullptr;
  h.valid = h.closed = h.cleared = false;
  h.reopened = 0;
  r.fsr.ids = nullptr;
  if (r.ids.used && r.ids.w == width && r.ids.h == height) {
    r.fsr.ids = r.ids.color.get();
    r.List().barriers(plume::RenderBarrierStage::GRAPHICS,
                      plume::RenderTextureBarrier(r.ids.color.get(), plume::RenderTextureLayout::SHADER_READ));
  }
  r.fsr_depth = r.fsr_color[0] = r.fsr_color[1] = 0;
}

// Matriz c218-c221 de los draws de escena que escriben profundidad: movimiento de la cámara.
void RecordFsrDraw(Renderer& r, const Cmd& c) {
  if ((Reg(r, 0x2200) & 6) != 6 || !r.have_consts) return;
  const auto* vs = FindShader(r, r.state[kStateVertexShader]);
  if (!vs) return;
  auto& m = r.fsr_matrix[r.state[kStateVertexShader]];
  if (m.first != vs->hash) {
    m = {vs->hash, uint8_t(0)};
    // Tabla de constantes del contenedor (D3DXSHADER_CONSTANTTABLE).
    const uint32_t header = r.state[kStateVertexShader] + native::kVsHeader, at = G32(header + 16);
    if (at && at < 0x10000) {
      const uint32_t table = header + at + 4, count = G32(table + 12), info = G32(table + 16);
      uint32_t covered = 0;
      for (uint32_t i = 0; i < std::min(count, 256u) && info < 0x10000; ++i) {
        const uint32_t set_index = G32(table + info + i * 20 + 4), n = G32(table + info + i * 20 + 8) >> 16;
        if ((set_index >> 16) != 2) continue;
        const uint32_t first = set_index & 0xFFFF;
        for (uint32_t k = 0; k < 4; ++k)
          if (218 + k >= first && 218 + k < first + n) covered |= 1u << k;
        // ACE_mWorld (c168, 3 registros: columnas de la matriz del mundo).
        for (uint32_t k = 0; k < 3; ++k)
          if (168 + k >= first && 168 + k < first + n) covered |= 16u << k;
      }
      if (REXCVAR_GET(ac6_vk_dump_vs_constants)) {  // nombres de las constantes float del VS (depuración)
        std::string s;
        for (uint32_t i = 0; i < std::min(count, 256u) && info < 0x10000; ++i) {
          const uint32_t e = table + info + i * 20, name = G32(e), set_index = G32(e + 4), n = G32(e + 8) >> 16;
          if ((set_index >> 16) != 2 || name >= 0x10000) continue;
          std::string nm;
          for (uint32_t k = 0; k < 48; ++k) {
            const char ch = char(*Guest(table + name + k));
            if (!ch) break;
            nm += (ch >= 32 && ch < 127) ? ch : '?';
          }
          s += " " + nm + "=c" + std::to_string(set_index & 0xFFFF) + "/" + std::to_string(n);
        }
        REXLOG_WARN("AC6 VK constantes VS {:016X}:{}", vs->hash, s);
      }
      m.second = uint8_t((covered & 15) == 15 ? ((covered & 0x70) == 0x70 ? 3 : 1) : 0);
    }
  }
  if (!m.second || r.fsr.draws.size() >= 4096) return;
  std::array<float, 16> rows;
  std::memcpy(rows.data(), &r.consts[218 * 4], sizeof(rows));
  const uint64_t key = vs->hash ^ (uint64_t(r.state[kStateIndexAddress] + c.c * 2) * 0x9E3779B97F4A7C15ull) ^
                       (uint64_t(c.b) << 37) ^ (uint64_t(c.a) << 21);
  r.fsr.draws.emplace_back(key, rows);
  // Cámara exacta: VP = World⁻¹ · WVP (vector fila). Unas pocas por cuadro bastan para el consenso.
  if ((m.second & 2) && r.fsr.cameras.size() < 128) {
    double inv[4][8] = {};
    for (int row = 0; row < 4; ++row) {
      for (int col = 0; col < 3; ++col) inv[row][col] = std::bit_cast<float>(r.consts[(168 + col) * 4 + row]);
      inv[row][3] = row == 3 ? 1.0 : 0.0;
      inv[row][4 + row] = 1.0;
    }
    bool ok = true;
    for (int col = 0; col < 4 && ok; ++col) {
      int p = col;
      for (int k = col + 1; k < 4; ++k)
        if (std::abs(inv[k][col]) > std::abs(inv[p][col])) p = k;
      if (!(std::abs(inv[p][col]) > 1e-12)) {
        ok = false;
        break;
      }
      if (p != col)
        for (int j = 0; j < 8; ++j) std::swap(inv[p][j], inv[col][j]);
      const double f = 1.0 / inv[col][col];
      for (int j = 0; j < 8; ++j) inv[col][j] *= f;
      for (int k = 0; k < 4; ++k) {
        const double g2 = inv[k][col];
        if (k == col || g2 == 0.0) continue;
        for (int j = 0; j < 8; ++j) inv[k][j] -= g2 * inv[col][j];
      }
    }
    if (ok) {
      std::array<float, 16> vp;
      for (int a = 0; a < 4; ++a)
        for (int b = 0; b < 4; ++b) {
          double sum = 0.0;
          for (int k = 0; k < 4; ++k) sum += inv[a][k + 4] * double(rows[k * 4 + b]);
          vp[a * 4 + b] = float(sum);
        }
      r.fsr_cam_vp = vp;
      r.fsr_cam_pending = true;
    }
  }
  if (r.ids.keys && r.ids.keys->count(key)) {
    r.ids.draw = true;
    r.ids.draw_key = key;
    r.ids.draw_matrix = rows;
  }
}  // luminancia adaptada: lerp(anterior, actual, k)
// Arreglos del juego sobre la instantánea del draw.
void ApplyGameFixes(Renderer& r, Cmd& c) {
  r.terrain_hd = r.trail_mask = false;
  r.ids.draw = false;
  r.fsr_cam_pending = false;
  if (!g_memory) return;
  const auto* ps = FindShader(r, r.state[kStatePixelShader]);
  const uint64_t ph = ps ? ps->hash : 0;
  if (g_replaces && rex::graphics::ac6fsr::Active()) RecordFsrDraw(r, c);
  if (ph == kCompositorPs && g_replaces) ac6::NotifyWorldCompositorDraw();
  if (c.a == 1 && ph == kTrailPs) r.trail_mask = true;
  if (ph == kEyeAdaptPs && r.have_consts) {
    // k es proporcional al tiempo del cuadro: tras un tirón pasaba de 1 y la exposición se pasaba de
    // largo (imagen casi negra unos cuadros).
    uint32_t& k = r.consts[1024 + 104 * 4];
    const float speed = float(REXCVAR_GET(ac6_exposure_speed)), k0 = std::bit_cast<float>(k);
    const float k1 = std::min(k0, 0.4f) * speed;
    if (k1 != k0) {
      k = std::bit_cast<uint32_t>(k1);
      r.alu_dirty = true;
      r.consts_patched = true;
    }
  }
  r.marker_quads = false;
  if (REXCVAR_GET(ac6_widescreen) && g_replaces) {
    // Pantalla ancha: la interfaz 2D se encoge en X (la ventana la estira de vuelta).
    const uint64_t code = VsCodeHash(r);
    const float half = std::abs(RegF(r, 0x210F));
    if (r.have_consts && ac6::WidescreenPatchUiOrtho(r.consts.data(), code, half >= 1.0f && half < 576.0f))
      r.alu_dirty = r.consts_patched = true;
    r.marker_quads = c.a == 13 && r.inline_data.empty() && ac6::WidescreenWantsMarkerQuadFix(code);
  }
  if (c.a == 5 && c.flags && REXCVAR_GET(ac6_terrain_hd)) {
    const auto* vs = FindShader(r, r.state[kStateVertexShader]);
    if (vs && (vs->hash == kTerrainVs[0] || vs->hash == kTerrainVs[1]))
      if (const uint32_t ring = TerrainRing()) {
        uint32_t& w = r.state[kStateFetch + 95 * 2];
        w = (ring & ~3u) | (w & 3u);
        r.terrain_hd = true;
      }
  }
  if (c.a == 13 && c.b == 8 && REXCVAR_GET(ac6_flare_drop_quad2) && VsCodeHash(r) == kFlareVsCode) {
    c.b = 4;  // el segundo cartel (vértices 4-7) no se ve en la consola
    static bool s_once = false;
    if (!s_once) REXLOG_WARN("AC6 VK: segundo cartel del destello descartado");
    s_once = true;
  }
}

// Paso 9: toma la instantánea del draw. Más adelante (pasos 10-14) aquí se graba el draw.
void ProcessDraw(Renderer& r, const Cmd& c_in, const uint32_t* payload) {
  Cmd c = c_in;
  ++r.state_draws;
  r.draw_primitives += c.b;
  if (c.flags) ++r.indexed_draws;
  if (c.payload == kNoPayload || !payload) return;
  using PClock = std::chrono::steady_clock;
  const bool timed = r.frame_number % kProfEvery == 0;
  auto pt = timed ? PClock::now() : PClock::time_point{};
  auto lap = [&](int i) {
    if (!timed) return;
    const auto n = PClock::now();
    r.prof_us[i] += kProfEvery * uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(n - pt).count());
    pt = n;
  };
  const uint32_t* s = payload + c.payload;
  for (uint32_t i = 0; i < kStateHeaderWords; ++i) r.state[i] = s[i];
  for (uint32_t i = kStateHeaderWords; i < kStateWords; ++i) r.state[i] = Swap32(s[i]);
  const uint32_t* tail = s + kStateWords;
  r.vs_code.assign(tail, tail + s[kStateVsCodeWords]);
  tail += s[kStateVsCodeWords];
  r.inline_data.assign(tail, tail + s[kStateInlineWords]);
  if (c.const_payload != kNoPayload) {
    const uint32_t* k = payload + c.const_payload;
    const uint32_t* block = k + kConstMaskWords;
    for (uint32_t m = 0; m < kConstMaskWords; ++m)
      for (uint32_t bits = k[m]; bits; bits &= bits - 1) {
        const uint32_t at = (m * 32 + uint32_t(std::countr_zero(bits))) * kConstBlockWords;
        for (uint32_t i = 0; i < kConstBlockWords; ++i) r.consts_game[at + i] = Swap32(block[i]);
        if (!r.consts_patched) std::memcpy(&r.consts[at], &r.consts_game[at], 4 * kConstBlockWords);
        block += kConstBlockWords;
      }
    if (r.consts_patched) {
      r.consts = r.consts_game;  // un arreglo del draw anterior no pasa a este
      r.consts_patched = false;
    }
    r.have_consts = true;
    ++r.const_uploads;
  }
  if (c.const_payload != kNoPayload) r.alu_dirty = true;
  if (!std::equal(r.bool_loop.begin(), r.bool_loop.end(), r.state.begin() + kStateBoolLoop)) {
    std::copy_n(r.state.begin() + kStateBoolLoop, kBoolLoopWords, r.bool_loop.begin());
    r.shared_dirty = true;
  }
  if (r.recording) ApplyGameFixes(r, c);
  lap(0);
  if (r.recording && g_memory) PrepareTextures(r);
  lap(1);
  if (r.recording && g_memory) PrepareVertices(r, c);
  lap(3);
  {
    // Prueba alfa (RB_COLORCONTROL y RB_ALPHA_REF) y sesgo de exponente de RB_COLOR_INFO.
    const uint32_t control = Reg(r, 0x2202);
    const uint32_t func = (control & 8) ? (control & 7) : 7;
    const float ref = RegF(r, 0x210E);
    const int32_t bias = int32_t(Reg(r, 0x2001) << 6) >> 26;
    const float scale = std::ldexp(1.0f, bias);
    std::array<float, 6> point{};
    if (c.a == 1) {
      // PA_SU_POINT_SIZE y PA_SU_POINT_MINMAX: radios en 1/16 de píxel.
      const uint32_t size = Reg(r, 0x2280), limits = Reg(r, 0x2281);
      const float xs = std::abs(RegF(r, 0x210F)), ys = std::abs(RegF(r, 0x2111));
      point = {1.0f / std::max(xs, 1.0f), 1.0f / std::max(ys, 1.0f), float(size >> 16) / 8.0f, 1.0f,
               float(limits & 0xFFFF) / 8.0f, float(limits >> 16) / 8.0f};
    }
    if (point != r.point) {
      r.point = point;
      r.shared_dirty = true;
    }
    if (func != r.alpha_func || ref != r.alpha_ref || scale != r.color_scale) {
      r.alpha_func = func;
      r.alpha_ref = ref;
      r.color_scale = scale;
      r.shared_dirty = true;
    }
  }
  UploadConstants(r);
  lap(2);
  const uint64_t done_before = r.draws_done;
  if (r.recording && r.draw_vertices_ok && r.layout && r.draw_consts.vs && r.draw_consts.ps &&
      r.draw_consts.shared && kDrawEnabled)
    RecordDraw(r, c);
  lap(4);
  if (r.trace) (r.draws_done != done_before ? r.trace_draws : r.trace_skipped)++;
  if (r.trace && (c.a == 8 || (c.a == 13 && c.b == 4))) TraceRect(r, r.draws_done != done_before);
  if (!r.have_consts) ++r.draws_without_consts;
  if (!r.state[kStateVertexShader] || !r.state[kStatePixelShader]) ++r.draws_no_shader;
  if (timed && r.shader_pairs.size() < 65536)
    r.shader_pairs.insert((uint64_t(r.state[kStateVertexShader]) << 32) | r.state[kStatePixelShader]);
}

std::string StateSummary(const Renderer& r, double f) {
  return fmt::format(
      "{:.1f} draws ({:.1f} con índices, {:.0f} vértices/índices), constantes ALU subidas {:.1f} "
      "veces, {:.1f} draws sin constantes, {:.1f} sin shader, {} pares VS/PS distintos; anillo de "
      "constantes {:.1f} KB por cuadro, compartidas subidas {:.1f} veces, {} sin sitio",
      r.state_draws / f, r.indexed_draws / f, r.draw_primitives / f, r.const_uploads / f,
      r.draws_without_consts / f, r.draws_no_shader / f, r.shader_pairs.size(),
      r.const_bytes / f / 1024.0, r.shared_uploads / f, r.ring_overflows) +
      fmt::format(
          "; vértices: {:.1f} draws listos, {:.1f} sin VS traducido, {:.1f} con fetch no válida, "
          "{:.1f} con formato sin soportar, {:.1f} entradas sin parche a cero; {} búferes en caché, subidos {:.2f} MB y comprobados "
          "{:.1f} MB por cuadro ({:.2f} ms de XXH3), índices {:.2f} MB por cuadro, {} sin sitio",
          r.draws_vertices_ok / f, r.draws_no_vs / f, r.draws_bad_fetch / f, r.draws_bad_format / f,
          r.unpatched_inputs / f, r.vertex_buffers.size(), r.vb_uploaded_bytes / f / 1048576.0,
          r.vb_hashed_bytes / f / 1048576.0, r.vb_hash_us / f / 1000.0, r.ib_bytes / f / 1048576.0,
          r.index_overflows) +
      fmt::format(" (anillo de dinámicos {:.2f} MB por cuadro, {:.1f} búferes nuevos, {} sin sitio)",
                  r.vb_ring_bytes / f / 1048576.0, r.vb_created / f, r.vb_ring_overflows) +
      fmt::format(
          "; texturas: {:.1f} usos por cuadro, {} en caché, {:.1f} creadas y {:.2f} MB subidos por "
          "cuadro, {:.1f} MB comprobados ({:.1f} solo por muestra), {:.1f} sin soportar, {:.1f} no válidas, {} samplers",
          r.tex_binds / f, r.textures.size(), r.tex_created / f, r.tex_uploaded_bytes / f / 1048576.0,
          r.tex_hashed_bytes / f / 1048576.0, r.tex_sampled / f, r.tex_unsupported / f, r.tex_bad / f, r.samplers.size()) +
      fmt::format(
          "; draws grabados {:.1f} por cuadro (sin hacer: {:.1f} por primitiva, {:.1f} en coordenadas "
          "de pantalla, {:.1f} sin destino, {:.1f} sin pipeline); {} pipelines ({} nuevos, {:.1f} ms)",
          r.draws_done / f, r.draws_skipped_prim / f, r.draws_skipped_screen / f, r.draws_no_target / f,
          r.draws_no_pipeline / f, r.pipelines.size(), r.pipelines_created, r.pipeline_us / 1000.0) +
      fmt::format("; copias entre superficies: {:.1f} hechas, {:.1f} cambiadas por un borrado, {:.1f} "
                  "sin hacer (formato o pitch distintos)", g_surface_copies / f, g_surface_clears / f,
                  g_surface_skipped / f) +
      fmt::format("; resolves: {:.1f} copiados en la GPU, {:.1f} de profundidad hechos, {:.1f} de "
                  "profundidad sin hacer, {:.1f} con destino no válido, {} destinos, {:.1f} lecturas de "
                  "textura desde ellos, {:.2f} destinos creados y {:.2f} alternos reutilizados",
                  r.resolve_copies / f, r.resolve_depth / f, r.resolve_skipped_depth / f, r.resolve_bad_dest / f,
                  r.resolved.size(), r.tex_from_resolve / f, r.resolve_targets_created / f, r.resolve_targets_reused / f) +
      fmt::format(" (primitivas sin hacer: 1 puntos {:.1f}, 8 rectángulos {:.1f}, otras {:.1f})",
                  r.skipped_prims[1] / f, r.skipped_prims[8] / f,
                  (r.draws_skipped_prim - r.skipped_prims[1] - r.skipped_prims[8]) / f);
}

}  // namespace ac6::vk::detail
