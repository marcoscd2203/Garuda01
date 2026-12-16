// AC6 Vulkan: renderer propio sobre plume (ver ac6_vk.h y documentos/PLAN-VULKAN.md). Este archivo lleva la cola
// (hilo del juego -> hilo de grabación), la captura y reproducción y los ganchos; las superficies, texturas,
// pipelines y draws están en ac6_vk_*.cpp, con lo compartido en ac6_vk_internal.h.
//
// Hilo del juego -> cola de registros -> hilo de grabación. En modo «sombra» el hilo de grabación
// usa un dispositivo plume propio y mantiene una textura (con su framebuffer) por superficie del
// juego (clave de D3DSurface: base de EDRAM, pitch, alto, muestras, formato y color/Z), ejecuta los
// borrados del juego sobre ellas con el valor que el juego pasa a D3DDevice_Clear y envía una
// lista de órdenes por cuadro con dos marcas de tiempo. También lleva el modelo de copias entre
// superficies (mismo criterio que ac6_native_surfaces.cpp).
//
// Paso 4, captura y reproducción: ac6_vk_capture graba los registros de la cola de N cuadros y una
// foto de la memoria física del invitado (512 MB); ac6_vk_replay los reproduce en el propio
// Garuda.exe antes de arrancar el juego, escribe un informe con la huella de cada superficie y sale.

#include "../ac6_autotest.h"
#include "ac6_vk_internal.h"
#include <psapi.h>
#include <intrin.h>

REXCVAR_DECLARE(int32_t, ac6_vk_texture_reserve_mb);
REXCVAR_DEFINE_INT32(ac6_vk_vertex_reserve_mb, -1, "AC6/Vulkan",
                     "Memory reserved at startup for the game's vertex buffers, in MB (-1 = by the PC's RAM, 0 = none; "
                     "avoids in-flight hitches)");
REXCVAR_DEFINE_INT32(ac6_vk_target_reserve_mb, -1, "AC6/Vulkan",
                     "Video memory reserved at startup for render and resolve targets, in MB (-1 = by the card's VRAM, "
                     "0 = none; avoids in-flight hitches)");


REXCVAR_DEFINE_BOOL(ac6_vk_async_vertices, true, "AC6/Vulkan",
                    "Copy the game's dynamic vertices to the frame ring on a helper thread");
REXCVAR_DEFINE_DOUBLE(ac6_vk_trace_at, 0.0, "AC6/Vulkan",
                      "Segundo de la prueba en que se saca la traza de un cuadro (0: en vuelo)");
REXCVAR_DEFINE_DOUBLE(ac6_vk_dump_seconds, 0.0, "AC6/Vulkan",
                      "Paso 17: cada cuántos segundos se vuelca a BMP la imagen del renderer propio "
                      "(junto a las capturas de ac6_screenshot_dir, como vk-t*.bmp; 0 = no)");
REXCVAR_DEFINE_DOUBLE(ac6_exposure_speed, 1.0, "AC6/Graphics",
                      "Velocidad con la que la exposición automática se adapta (1 = la del juego; menos = cambios de brillo más lentos)")
    .range(0.05, 1.0);
REXCVAR_DEFINE_STRING(ac6_vk_exposure_log, "", "AC6/Vulkan", "Depuración: CSV con las luminancias 1x1 de cada cuadro");
REXCVAR_DEFINE_BOOL(ac6_vk_vram_vertices, true, "AC6/Vulkan", "Vértices estáticos en la memoria de la tarjeta (necesita Resizable BAR)");
REXCVAR_DEFINE_BOOL(ac6_vk_pm4_consts, false, "AC6/Vulkan",
                    "Lee las constantes ALU que D3D y el juego escriben con SET_CONSTANT en el búfer de comandos");
REXCVAR_DEFINE_BOOL(ac6_vk_draws, true, "AC6/Vulkan",
                    "Paso 14: graba los draws del juego en el renderer propio");
REXCVAR_DEFINE_STRING(ac6_vk_renderer, "todo", "AC6/Vulkan",
                      "Renderer Vulkan propio: todo (el único modo; "
                      "cualquier otro valor se trata como todo)");
REXCVAR_DEFINE_DOUBLE(ac6_vk_scale, 0.0, "AC6/Vulkan",
                      "Escala de las superficies del renderer propio (1.5 = 1080p nativo; 0 = la de los ajustes)");
REXCVAR_DEFINE_STRING(ac6_upscale_quality, "manual", "AC6/Vulkan",
                      "Resolución interna según la pantalla con FSR: manual | native | quality (1.5) | "
                      "balanced (1.7) | performance (2) | ultra (3)");
REXCVAR_DEFINE_BOOL(ac6_vk_pipelines_only, false, "AC6/Vulkan",
                    "Compilador: crea todos los pipelines del pack (sin arrancar el juego), los deja en la caché "
                    "del controlador y cierra");
REXCVAR_DEFINE_BOOL(ac6_vk_gamma, true, "AC6/Vulkan",
                    "E1.1: el renderer propio aplica la rampa de gamma del juego. Sin efecto con FSR 3.1, DLSS, XeSS o NIS, que componen antes de la gamma");
REXCVAR_DEFINE_BOOL(ac6_vk_pass_times, false, "AC6/Vulkan",
                    "Diagnóstico: tiempo de GPU por pase y resolves que nadie lee, en el registro");
REXCVAR_DEFINE_STRING(ac6_vk_capture, "", "AC6/Vulkan",
                      "Archivo de captura del renderer propio (vacío = sin captura; requiere modo sombra)");
REXCVAR_DEFINE_DOUBLE(ac6_vk_capture_start, 60.0, "AC6/Vulkan",
                      "Segundos desde el arranque del renderer propio hasta que empieza la captura");
REXCVAR_DEFINE_BOOL(ac6_vk_capture_flight, false, "AC6/Vulkan", "La captura espera a estar en vuelo");
REXCVAR_DEFINE_BOOL(ac6_vk_dump_vs_constants, false, "AC6/Vulkan",
                    "Depuración: escribe en el registro las constantes con nombre de cada VS de escena (una vez por shader)");
REXCVAR_DEFINE_STRING(ac6_vk_skip_ps, "", "AC6/Vulkan", "Depuración: en el cuadro de la traza no dibuja con estos objetos de shader (hexadecimal, separados por comas)");
REXCVAR_DEFINE_STRING(ac6_vk_skip_draws, "", "AC6/Vulkan",
                      "Depuración: en el cuadro de la traza (o de la reproducción) no dibuja los draws con número desde-hasta (decimal; uno solo vale)");
REXCVAR_DEFINE_INT32(ac6_vk_dump_draw, 0, "AC6/Vulkan",
                     "Depuración: en el cuadro de la traza escribe los índices y las posiciones de este draw (número)");
REXCVAR_DEFINE_STRING(ac6_vk_replay_dump, "", "AC6/Vulkan",
                      "Carpeta donde la reproducción vuelca los pasos del último cuadro (BMP)");
REXCVAR_DEFINE_INT32(ac6_vk_capture_frames, 3, "AC6/Vulkan", "Cuadros que graba la captura");
REXCVAR_DEFINE_BOOL(ac6_vk_capture_memory, true, "AC6/Vulkan",
                    "La captura incluye la memoria física del invitado (512 MB)");
REXCVAR_DEFINE_STRING(ac6_vk_replay, "", "AC6/Vulkan",
                      "Reproduce esta captura sin arrancar el juego, escribe <captura>.informe.txt y sale");
REXCVAR_DEFINE_INT32(ac6_vk_replay_loops, 1, "AC6/Vulkan",
                     "Veces que se reproduce la captura (para medir tiempos)");

namespace rex::kernel::xboxkrnl {
void Ac6TakeThreadWaits(uint32_t& count, double& total_ms, double& max_ms, const char*& max_what,
                        uint32_t& max_object, uint32_t& max_lr);
}
void Ac6TakeGpuWait(uint64_t& us, uint32_t& n);
namespace ac6::vk::detail {


std::string Describe(const SurfKey& k) {
  return fmt::format("{} b{} p{} h{} {}x f{}", k.depth ? "Z" : "C", k.base, k.pitch, k.height,
                     1u << k.samples, k.format);
}

uint32_t Swap32(uint32_t v) { return _byteswap_ulong(v); }

uint32_t U32(const uint8_t* base, uint32_t a) {
  return rex::memory::load_and_swap<uint32_t>(base + a);
}
const uint8_t* Guest(uint32_t a) {
  if (a >= 0xA0000000u) return g_memory->physical_membase() + native::GpuPhysical(a);
  return g_memory->virtual_membase() + a;
}
uint32_t G32(uint32_t a) { return rex::memory::load_and_swap<uint32_t>(Guest(a)); }

SurfKey ReadKey(uint32_t object, bool depth, const uint8_t* base) {
  const uint32_t info = U32(base, object + native::kSurfaceInfo);
  const uint32_t edram = U32(base, object + native::kSurfaceEdramInfo);
  SurfKey k;
  k.base = edram & 0xFFF;
  k.format = depth ? (edram >> 16) & 1 : (edram >> 16) & 0xF;
  k.pitch = info & 0x3FFF;
  k.samples = (info >> 16) & 3;
  // D3DSurface +0x24: alto - 1 en los bits 3-15 (ver ac6_native_surfaces.cpp).
  k.height = ((U32(base, object + 0x24) >> 3) & 0x1FFF) + 1;
  k.depth = depth;
  return k;
}

// Superficies enlazadas en el dispositivo del juego.
void ReadBound(uint32_t device, const uint8_t* base, Cmd& c) {
  for (uint32_t r = 0; r < 4; ++r)
    if (const uint32_t rt = U32(base, device + native::kDevRenderTargets + 4 * r)) {
      c.mask |= 1u << r;
      c.keys[r] = ReadKey(rt, false, base);
    }
  if (const uint32_t ds = U32(base, device + native::kDevDepthStencil)) {
    c.mask |= 1u << 4;
    c.keys[4] = ReadKey(ds, true, base);
  }
}

// Añade un trozo al payload y devuelve su posición.
uint32_t AppendPayload(std::vector<uint32_t>& v, const uint32_t* data, uint32_t words) {
  const uint32_t at = uint32_t(v.size());
  v.insert(v.end(), data, data + words);
  return at;
}

// Cierre: el título se termina con TerminateThread. Si un hilo del juego muere dentro de Push con g_queue_mutex
// tomado, el cierre del renderer se queda esperando ese candado para siempre (Garuda.exe no salía). Antes de
// terminar el título se cierra esta puerta y se espera a que nadie esté dentro.
std::atomic<bool> g_guest_closing{false};
std::atomic<int> g_guest_inside{0};
struct GuestGate {
  bool open;
  GuestGate() {
    g_guest_inside.fetch_add(1, std::memory_order_acq_rel);
    open = !g_guest_closing.load(std::memory_order_acquire);
  }
  ~GuestGate() { g_guest_inside.fetch_sub(1, std::memory_order_acq_rel); }
};

// Encola una orden; `state` y `consts` (paso 9) son su instantánea y sus constantes ALU, que van
// al payload del lote (y al de la captura, con las posiciones de la captura).
void Push(const Cmd& c, const uint32_t* state, uint32_t state_words,
          const uint32_t* consts, uint32_t const_words) {
  GuestGate gate;
  if (!gate.open) return;
  uint64_t pushed;
  {
    std::unique_lock lock(g_queue_mutex);
    // Cola llena: el hilo de grabación va atrasado (se lleva la cola entera cada vez que despierta). Antes la
    // orden se tiraba y faltaba geometría sin aviso; ahora el juego espera a que haya sitio. Solo si el hilo de
    // grabación no la vacía en 5 s (colgado) se descarta, y queda en el registro.
    if (g_queue.size() >= kMaxQueue && !g_stop) {
      g_queue_waits.fetch_add(1, std::memory_order_relaxed);
      g_queue_cv.notify_one();
      g_space_cv.wait_for(lock, std::chrono::seconds(5), [] { return g_stop || g_guest_closing.load(std::memory_order_relaxed) || g_queue.size() < kMaxQueue; });
    }
    if (g_queue.size() >= kMaxQueue) {
      if (g_dropped.fetch_add(1, std::memory_order_relaxed) % 10000 == 0 && !g_stop)
        REXLOG_ERROR("AC6 Vulkan: cola de órdenes llena 5 s (hilo de grabación sin avanzar): se descartan órdenes ({} en total)",
                     g_dropped.load());
      // Las constantes van por diferencias: el siguiente draw tiene que llevarlas enteras.
      if (consts) g_force_consts.store(true, std::memory_order_relaxed);
      return;
    }
    if (g_cap.on) {
      Cmd k = c;
      if (state) k.payload = AppendPayload(g_cap.payload, state, state_words);
      if (consts) k.const_payload = AppendPayload(g_cap.payload, consts, const_words);
      g_cap.cmds.push_back(k);
    }
    if (g_queue.size() >= kMaxQueue) {
      g_dropped.fetch_add(1, std::memory_order_relaxed);
      // Las constantes van por diferencias: el siguiente draw tiene que llevarlas enteras.
      if (consts) g_force_consts.store(true, std::memory_order_relaxed);
      return;
    }
    Cmd k = c;
    if (state) k.payload = AppendPayload(g_payload, state, state_words);
    if (consts) k.const_payload = AppendPayload(g_payload, consts, const_words);
    g_queue.push_back(k);
    pushed = ++g_pushed;
  }
  if (c.type == CmdType::kFrame || c.type == CmdType::kSwap || pushed % 64 == 0) g_queue_cv.notify_one();
}

// Paso 14: valor de un registro de contexto de la instantánea (orden del anfitrión).
uint32_t Reg(const Renderer& r, uint32_t reg) {
  static constexpr auto kPos = [] {
    std::array<uint16_t, 0x400> t{};
    uint16_t pos = uint16_t(kStateRegs);
    for (const native::RegBlock& b : native::kRegBlocks)
      for (uint32_t i = 0; i < b.count; ++i) t[b.first - 0x2000 + i] = pos++;
    return t;
  }();
  const uint16_t at = reg - 0x2000 < kPos.size() ? kPos[reg - 0x2000] : 0;  // 0: no está en la instantánea
  return at ? r.state[at] : 0;
}
float RegF(const Renderer& r, uint32_t reg) { return std::bit_cast<float>(Reg(r, reg)); }

void Process(Renderer& r, const Cmd& c_in, const uint32_t* payload) {
  if (r.lost) return;
  // Borrados y resolves dentro del tiling: sobre las superficies a tamaño completo.
  const Cmd c = (r.tiling && (c_in.type == CmdType::kClear || c_in.type == CmdType::kResolve))
                    ? Expanded(r, c_in) : c_in;
  if (c.type == CmdType::kSwap) r.swap_seen = true;
  if (c.type == CmdType::kSwap || (c.type == CmdType::kFrame && !r.swap_seen)) {
    if (c.type == CmdType::kSwap) {
      ++r.swaps;
      if (r.trace && !r.trace_dir.empty())
        if (const auto it = r.resolved.find(c.fetch[1] & 0x1FFFF000u); it != r.resolved.end() && r.recording) {
          const auto u8 = (std::filesystem::u8path(r.trace_dir) / "final.bmp").u8string();
          DumpResolved(r, it->second, std::string(u8.begin(), u8.end()));
        }
      if (r.trace && !r.trace_log.empty()) {
        TraceEvent(r, fmt::format("SWAP front 0x{:08X}", c.a));
        r.trace = false;
        REXLOG_WARN("AC6 VK traza de un cuadro:\n{}", r.trace_log);
      } else if (r.trace) {
        r.trace_log = "  (inicio)\n";
      }
      RequestDump(r, c);
      r.present_frame = g_presenting;
      if (g_replaces) ac6::WidescreenNotifySwapSource(r.resolved.count(c.fetch[1] & 0x1FFFF000u) != 0, true);
      if (g_presenting && r.recording) {
        using F = plume::RenderFormat;
        const auto it = r.resolved.find(c.fetch[1] & 0x1FFFF000u);
        if (it != r.resolved.end() && it->second.texture &&
            (it->second.format == F::R8G8B8A8_UNORM || it->second.format == F::R10G10B10A2_UNORM))
        {
          const bool disc_movie = c.flags != 0;
          if (!disc_movie) PrepareFsr(r, it->first, it->second.width, it->second.height);
          plume::RenderTexture* gamma = ApplyGamma(r, it->second, disc_movie);
          r.present_copied = present::Copy(r.device.get(), &r.List(), gamma ? gamma : it->second.texture.get(),
                                           it->second.width, it->second.height,
                                           it->second.format == F::R10G10B10A2_UNORM,
                                           disc_movie ? nullptr : &r.fsr, gamma != nullptr, c.movie);
        }
      }
    }
    if (!r.recording) BeginFrame(r);  // también los cuadros sin órdenes cuentan
    EndFrame(r);
    r.fsr.draws.clear();
    r.fsr.cameras.clear();
    r.fsr.objects.clear();
    r.ids.used = false;
    r.ids.pending.clear();
    r.hud.pending.clear();
    r.ids.draws = 0;
    r.ids.numbers.clear();
    r.hud.image = nullptr;
    r.hud.valid = r.hud.closed = r.hud.cleared = false;
    r.hud.reopened = 0;
    r.fsr_frame = g_replaces && rex::graphics::ac6fsr::Active() && rex::graphics::ac6fsr::PrehudEnabled();
    r.ids.keys = g_replaces && rex::graphics::ac6fsr::Active() ? rex::graphics::ac6fsr::DynamicKeys() : nullptr;
    r.jitter_on = g_replaces && rex::graphics::ac6fsr::NextExternalJitter(r.jitter_x, r.jitter_y);
    return;
  }
  if (c.type == CmdType::kFrame) return;
  if (!r.recording) BeginFrame(r);
  switch (c.type) {
    case CmdType::kBind:
      if (r.trace) {
        TraceFlush(r);
        r.trace_target = BoundText(c);
      }
      ++r.binds;
      r.bound_mask = c.mask;
      for (uint32_t i = 0; i < 5; ++i) r.bound_raw[i] = c.keys[i];
      RebindKeys(r);
      break;
    case CmdType::kClear: {
      if (r.trace) TraceEvent(r, fmt::format("BORRADO flags 0x{:X} rects {} en [{}] (z {} stencil {} color 0x{:08X})", c.flags,
                                             c.rect_count, BoundText(c), c.z, c.stencil, c.color));
      for (uint32_t i = 0; i < 4; ++i)
        if (((c.mask >> i) & 1) && ((c.flags >> i) & 1))
          if (Image* img = Lookup(r, c.keys[i])) ClearImage(r, *img, c, false, false);
      const bool depth = c.flags & 0x10, stencil = c.flags & 0x20;
      if ((depth || stencil) && (c.mask & 0x10))
        if (Image* img = Lookup(r, c.keys[4])) ClearImage(r, *img, c, depth, stencil);
      break;
    }
    case CmdType::kResolve:
      if (r.trace)
        TraceEvent(r, fmt::format("RESOLVE #{} flags 0x{:X} de [{}] a textura 0x{:08X} (borrado z {} stencil {} color 0x{:08X}) rect {}:({},{})-({},{}) punto ({},{})",
                                  r.trace_seq, c.flags, BoundText(c), c.a, c.z, c.stencil, c.color, c.rect_count,
                                  c.rects[0][0], c.rects[0][1], c.rects[0][2], c.rects[0][3], c.dest_x, c.dest_y));
      ++r.resolves;
      if (r.recording) FlushHud(r);
      if (r.recording) ResolveToTexture(r, c);
      // Paso 8: el Resolve copia y luego borra la EDRAM de origen con los valores del juego
      // (0x100: color con pClearColor; 0x200: profundidad y stencil con ClearZ/ClearStencil),
      // limitado al rectángulo de origen si lo hay.
      if (c.flags & 0x300) {
        ++r.resolve_clears;
        // En el tiling el Resolve llega una vez por bloque: la superficie entera se borra con el último.
        // Antes, los bloques que faltan por resolver (cinemáticas de campaña) saldrían negros.
        Cmd clear = c;
        bool last_block = true;  // un bloque que no es el último: no se borra todavía
        if (r.tiling && c.rect_count == 1)
          for (uint32_t i = 0; i + 1 < r.tile_count; ++i)
            if (!std::memcmp(&c.rects[0], &r.tile_rects[i], sizeof(r.tile_rects[i]))) last_block = false;
        if (r.tiling) {
          const Image* src = (c.mask & 1) ? Lookup(r, c.keys[0]) : (c.mask & 0x10) ? Lookup(r, c.keys[4]) : nullptr;
          if (src && r.alias_keys.count(src->key)) clear = AliasResolve(r, c, *src), last_block = true;
          else if (last_block) clear.rect_count = 0;
        }
        if (!last_block) break;
        if ((c.flags & 0x100) && (c.mask & 1))
          if (Image* img = Lookup(r, c.keys[0])) ClearImage(r, *img, clear, false, false);
        if ((c.flags & 0x200) && (c.mask & 0x10))
          if (Image* img = Lookup(r, c.keys[4])) ClearImage(r, *img, clear, true, true);
      }
      break;
    case CmdType::kTilingBegin: {
      if (r.trace) {
        std::string rects;
        for (uint32_t i = 0; i < c.rect_count; ++i)
          rects += fmt::format(" ({},{})-({},{})", c.rects[i][0], c.rects[i][1], c.rects[i][2], c.rects[i][3]);
        TraceEvent(r, fmt::format("TILING inicio {} bloques{}, flags 0x{:X} en [{}]", c.a, rects, c.flags, BoundText(c)));
      }
      ++r.tiling_begins;
      r.tiles += c.a;
      // Tamaño completo: unión de los rectángulos de bloque.
      uint32_t w = 0, h = 0;
      for (uint32_t i = 0; i < c.rect_count; ++i) {
        w = std::max<uint32_t>(w, uint32_t(std::max(0, c.rects[i][2])));
        h = std::max<uint32_t>(h, uint32_t(std::max(0, c.rects[i][3])));
      }
      r.tiling = c.rect_count > 1 && w && h && w <= 8192 && h <= 8192;
      if (r.tiling) {
        ++r.tiling_expanded;
        r.tile_mask = c.mask;
        for (uint32_t i = 0; i < 5; ++i) r.tile_keys[i] = c.keys[i];
        r.tile_width = w;
        r.tile_height = h;
        r.tile_count = std::min<uint32_t>(c.rect_count, kMaxClearRects);
        for (uint32_t i = 0; i < r.tile_count; ++i)
          for (uint32_t j = 0; j < 4; ++j) r.tile_rects[i][j] = c.rects[i][j];
        r.alias_draws = 0;
        r.alias_latest.clear();
        RebindKeys(r);
      }
      // Sin el bit 0 (SKIP_FIRST_TILE_CLEAR), BeginTiling borra todo (ClearF con 0x3F), a superficie completa: los
      // rectángulos de c.rects son los bloques de tiling, no zonas de borrado.
      Cmd whole = r.tiling ? Expanded(r, c) : c;
      whole.rect_count = 0;
      const bool clear_tiles = !(c.flags & 1);
      for (uint32_t i = 0; i < 4; ++i)
        if (clear_tiles && ((c.mask >> i) & 1))
          if (Image* img = Lookup(r, whole.keys[i])) ClearImage(r, *img, whole, false, false);
      if (clear_tiles && (c.mask & 0x10))
        if (Image* img = Lookup(r, whole.keys[4])) ClearImage(r, *img, whole, true, true);
      break;
    }
    case CmdType::kTilingEnd:
      if (r.trace) TraceEvent(r, fmt::format("TILING fin (flags 0x{:X}, textura 0x{:08X})", c.flags, c.b));
      ++r.tiling_ends;
      r.tiling = false;
      RebindKeys(r);
      break;
    case CmdType::kGpuWait:
      ++r.gpu_waits;
      break;
    case CmdType::kGamma:
      ++r.gammas;
      break;
    case CmdType::kShader:
      ++(c.flags ? r.ps_created : r.vs_created);
      r.shader_cache.clear();
      r.shader_memo.fill({});
      break;
    case CmdType::kInlineQuads:
      ++r.inline_quads;
      r.inline_vertices += c.b;
      break;
    case CmdType::kDraw:
      ProcessDraw(r, c, payload);
      break;
    default:
      break;
  }
}

std::string HookSummary(const Renderer& r, double f) {
  return fmt::format(
      "Swap {:.2f}, tiling {:.1f} ({:.1f} rectángulos, {:.1f} a tamaño completo {}x{}) / fin {:.1f}, "
      "esperas a la GPU {:.1f}, gamma {:.2f}, quads en línea {:.1f} ({:.0f} vértices); shaders "
      "creados VS {} PS {}",
      r.swaps / f, r.tiling_begins / f, r.tiles / f, r.tiling_expanded / f, r.tile_width,
      r.tile_height, r.tiling_ends / f, r.gpu_waits / f, r.gammas / f, r.inline_quads / f,
      r.inline_vertices / f, r.vs_created, r.ps_created);
}

void MaybeReport(Renderer& r) {
  if (!r.report) return;
  const auto now = std::chrono::steady_clock::now();
  const double secs = std::chrono::duration<double>(now - r.last_report).count();
  if (secs < 5.0) return;
  r.last_report = now;
  const double f = std::max<double>(1, double(r.frames));
  REXLOG_WARN(
      "AC6 VK sombra: {:.1f} cuadros/s; {} imágenes ({:.1f} MB); por cuadro: {:.0f} draws, {:.1f} "
      "enlaces, {:.1f} borrados de color, {:.1f} de Z/stencil ({:.1f} por rectángulos), {:.1f} "
      "resolves ({:.1f} con borrado), {:.1f} copias entre superficies, {:.1f} ahorradas por un "
      "borrado; GPU {:.3f} ms de media, {:.3f} máx; hilo de grabación ocupado {:.2f} ms por "
      "cuadro; {} órdenes descartadas, {} esperas por cola llena; PM4: {:.0f} constantes por cuadro, {} saltos",
      r.frames / secs, r.images.size(), double(r.image_bytes) / (1024.0 * 1024.0),
      double(g_draws.exchange(0)) / f, r.binds / f, r.color_clears / f, r.depth_clears / f,
      r.rect_clears / f, r.resolves / f, r.resolve_clears / f, r.copies / f, r.copies_saved / f,
      r.gpu_samples ? r.gpu_ms_sum / double(r.gpu_samples) : 0.0, r.gpu_ms_max,
      r.busy_us / f / 1000.0, g_dropped.load(), g_queue_waits.exchange(0), double(g_pm4_consts.exchange(0)) / f, g_pm4_misses.exchange(0));
  {
    std::string ops;
    for (uint32_t i = 0; i < 128; ++i)
      if (uint32_t v = g_pm4_ops[i].exchange(0)) ops += fmt::format(" {:02X}:{}", i, v);
    std::string ct;
    for (uint32_t i = 0; i < 8; ++i) ct += fmt::format(" {}", g_pm4_ctypes[i].exchange(0));
    REXLOG_WARN("AC6 VK PM4 paquetes:{}; SET_CONSTANT por tipo:{}; tipo 0: {} ({} en ALU); cabeceras malas {}", ops, ct,
                g_pm4_t0.exchange(0), g_pm4_t0_alu.exchange(0), g_pm4_bad.exchange(0));
  }
  {
    const uint64_t draw_ns = r.prof_us[0] + r.prof_us[1] + r.prof_us[2] + r.prof_us[3] + r.prof_us[4];
    const double busy_ns = double(r.busy_us) * 1000.0;
    REXLOG_WARN(
        "AC6 VK hilo por partes (ms por cuadro): estado {:.2f}, texturas {:.2f}, constantes {:.2f}, "
        "vértices {:.2f}, grabación {:.2f}, resto de órdenes {:.2f}",
        r.prof_us[0] / f / 1e6, r.prof_us[1] / f / 1e6, r.prof_us[2] / f / 1e6, r.prof_us[3] / f / 1e6,
        r.prof_us[4] / f / 1e6, std::max(0.0, busy_ns - double(draw_ns)) / f / 1e6);
    for (auto& v : r.prof_us) v = 0;
    REXLOG_WARN("AC6 VK grabación por tramos (ms por cuadro): preparación {:.2f}, pipeline {:.2f}, "
                "destino {:.2f}, enlaces {:.2f}, draw {:.2f}",
                r.rec_ns[0] / f / 1e6, r.rec_ns[1] / f / 1e6, r.rec_ns[2] / f / 1e6, r.rec_ns[3] / f / 1e6,
                r.rec_ns[4] / f / 1e6);
    for (auto& v : r.rec_ns) v = 0;
  }
  r.busy_us = 0;
  REXLOG_WARN("AC6 VK ganchos por cuadro: {}", HookSummary(r, f));
  if (!r.ring_by_key.empty()) {
    std::vector<std::pair<uint64_t, std::pair<uint64_t, uint64_t>>> top(r.ring_by_key.begin(), r.ring_by_key.end());
    std::sort(top.begin(), top.end(), [](auto& a, auto& b) { return a.second.first > b.second.first; });
    std::string t;
    for (size_t i = 0; i < top.size() && i < 8; ++i)
      t += fmt::format(" fin 0x{:08X}: {:.2f} MB y {:.1f} veces por cuadro;", uint32_t(top[i].first >> 2),
                       top[i].second.first / f / 1048576.0, top[i].second.second / f);
    REXLOG_WARN("AC6 VK vértices dinámicos ({} búferes):{}", top.size(), t);
    r.ring_by_key.clear();
  }
  REXLOG_WARN("AC6 VK estado por draw: {}", StateSummary(r, f));
  REXLOG_WARN("AC6 VK shaders: {}", shaders::Summary());
  r.tiling_expanded = 0;
  r.swaps = r.tiling_begins = r.tiling_ends = r.tiles = r.gpu_waits = r.gammas = r.inline_quads =
      r.inline_vertices = 0;
  r.frames = r.binds = r.copies = r.copies_saved = r.color_clears = r.depth_clears =
      r.rect_clears = r.resolves = r.resolve_clears = r.gpu_samples = 0;
  if (PassTimes() && r.pass_frames) {
    const double frames = double(r.pass_frames);
    r.pass_frames = 0;
    std::vector<std::pair<double, std::string>> top;
    for (const auto& [name, t] : r.pass_times)
      top.emplace_back(t.first / frames, fmt::format("{} x{:.1f}", name, double(t.second) / frames));
    std::sort(top.rbegin(), top.rend());
    for (size_t i = 0; i < std::min<size_t>(top.size(), 24); ++i) REXLOG_WARN("AC6 VK pase {:.3f} ms {}", top[i].first, top[i].second);
    for (const auto& [name, n] : r.unread) REXLOG_WARN("AC6 VK sin leer {:.2f} por cuadro {}", double(n) / frames, name);
    r.pass_times.clear();
    r.unread.clear();
  }
  r.gpu_ms_sum = r.gpu_ms_max = 0;
  r.state_draws = r.indexed_draws = r.draw_primitives = r.const_uploads = 0;
  r.draws_without_consts = r.draws_no_shader = r.const_bytes = r.shared_uploads = r.ring_overflows = 0;
  r.vb_ring_bytes = r.vb_created = 0;
  r.vb_uploaded_bytes = r.vb_hashed_bytes = r.vb_hash_us = r.ib_bytes = r.draws_vertices_ok =
      r.draws_no_vs = r.draws_bad_fetch = r.draws_bad_format = r.index_overflows = r.unpatched_inputs = 0;
  r.tex_sampled = r.tex_uploaded_bytes = r.tex_hashed_bytes = r.tex_created = r.tex_bad = r.tex_unsupported = r.tex_binds = 0;
  r.draws_done = r.draws_skipped_prim = r.draws_skipped_screen = r.draws_no_target = r.draws_no_pipeline =
      r.pipelines_created = r.pipeline_us = 0;
  r.skipped_prims.fill(0);
  g_surface_copies = g_surface_skipped = g_surface_clears = 0;
  r.resolve_copies = r.resolve_depth = r.resolve_skipped_depth = r.resolve_bad_dest = r.tex_from_resolve = 0;
  r.resolve_targets_created = r.resolve_targets_reused = 0;
  // Con VRAM de sobra las texturas sin usar se quedan (hasta cache_keep_frames); pasado el presupuesto, las que
  // llevan 600 cuadros sin usarse salen, como antes.
  uint64_t cached = 0;
  for (const auto& [key, t] : r.textures)
    if (t.texture) cached += t.bytes;
  r.tex_cache_bytes = cached;
  const bool tight = cached > r.tex_cache_budget || r.free_descriptors[0].size() < 2048 ||
                     r.free_descriptors[1].size() < 512 || r.free_descriptors[2].size() < 512;
  const uint64_t tex_keep = tight ? 600 : r.cache_keep_frames;
  for (auto it = r.textures.begin(); it != r.textures.end();) {
    if (it->second.used_frame + tex_keep < r.frame_number) {
      if (it->second.texture) r.tex_cache_bytes -= it->second.bytes;
      if (it->second.texture)
        r.retired_textures.push_back({std::move(it->second.texture), std::move(it->second.view),
                                      it->second.descriptor, it->second.dim, r.frame_number});
      it = r.textures.erase(it);
    } else {
      ++it;
    }
  }
  for (auto it = r.vertex_buffers.begin(); it != r.vertex_buffers.end();) {
    if (it->second.used_frame + r.vb_keep_frames < r.frame_number) {
      if (it->second.buffer) r.retired.push_back({std::move(it->second.buffer), r.frame_number});
      it = r.vertex_buffers.erase(it);
    } else {
      ++it;
    }
  }
}

void ThreadMain() {
  std::vector<Cmd> local;
  std::vector<uint32_t> local_payload;
  for (;;) {
    {
      std::unique_lock lock(g_queue_mutex);
      g_queue_cv.wait_for(lock, std::chrono::milliseconds(100),
                          [] { return g_stop || !g_queue.empty(); });
      if (g_stop) return;
      local.swap(g_queue);
      local_payload.swap(g_payload);
    }
    g_space_cv.notify_all();
    const auto t0 = std::chrono::steady_clock::now();
    // Lotes lentos (tirones): qué orden los retuvo y qué se creó.
    const uint64_t tex0 = g_r->tex_created, up0 = g_r->tex_uploaded_bytes, pipe0 = g_r->pipelines_created,
                   pus0 = g_r->pipeline_us;
    int64_t tus0[6];
    std::copy(std::begin(g_r->tex_us), std::end(g_r->tex_us), tus0);
    const int64_t wait0 = g_r->wait_us, ret0 = g_r->retire_us;
    int64_t worst_us = 0, worst_at = 0;
    CmdType worst = CmdType::kSwap;
    const uint64_t pre0 = g_r->tex_prehashed, prep0 = g_r->tex_prepared;
    PrefetchTextures(*g_r, local, local_payload.data());
    auto before = std::chrono::steady_clock::now();
    const int64_t prefetch_us = std::chrono::duration_cast<std::chrono::microseconds>(before - t0).count();
    g_r->tex_us[0] += std::chrono::duration_cast<std::chrono::microseconds>(before - t0).count();  // cuenta como huella
    uint64_t done_here = 0;  // se cuentan cuando sus copias de vértices estén hechas
    for (const Cmd& c : local) {
      int64_t cus0[6];
      std::copy(std::begin(g_r->tex_us), std::end(g_r->tex_us), cus0);
      const uint64_t ctex0 = g_r->tex_created, cup0 = g_r->tex_uploaded_bytes;
      const int64_t cpus0 = g_r->pipeline_us, cwait0 = g_r->wait_us, cret0 = g_r->retire_us;
      Process(*g_r, c, local_payload.data());
      ++done_here;
      const auto after = std::chrono::steady_clock::now();
      const int64_t us = std::chrono::duration_cast<std::chrono::microseconds>(after - before).count();
      before = after;
      if (us > worst_us) worst_us = us, worst = c.type, worst_at = &c - local.data();
      if (us > 40000 && g_r->report) {  // una sola orden muy lenta: en qué se fue el tiempo
        int64_t tex = 0;
        for (int i = 0; i < 6; ++i) tex += g_r->tex_us[i] - cus0[i];
        REXLOG_WARN("AC6 VK orden lenta: tipo {} n.º {}, {:.1f} ms; texturas {:.1f} ms ({} creadas, {:.1f} MB; huella {:.1f}, "
                    "remaster {:.1f}, reserva {:.1f}, destilado {:.1f}, copia {:.1f}, creación {:.1f}); pipelines {:.1f} ms; "
                    "espera GPU {:.1f} ms; retirar {:.1f} ms; resto {:.1f} ms",
                    int(c.type), &c - local.data(), us / 1000.0, tex / 1000.0, g_r->tex_created - ctex0,
                    (g_r->tex_uploaded_bytes - cup0) / 1048576.0, (g_r->tex_us[0] - cus0[0]) / 1000.0,
                    (g_r->tex_us[1] - cus0[1]) / 1000.0, (g_r->tex_us[2] - cus0[2]) / 1000.0,
                    (g_r->tex_us[3] - cus0[3]) / 1000.0, (g_r->tex_us[4] - cus0[4]) / 1000.0,
                    (g_r->tex_us[5] - cus0[5]) / 1000.0, (g_r->pipeline_us - cpus0) / 1000.0,
                    (g_r->wait_us - cwait0) / 1000.0, (g_r->retire_us - cret0) / 1000.0,
                    (us - tex - (g_r->pipeline_us - cpus0) - (g_r->wait_us - cwait0) - (g_r->retire_us - cret0)) / 1000.0);
      }
    }
    if (g_r->report && before - t0 > std::chrono::milliseconds(30)) {
      size_t left = 0;
      {
        std::lock_guard lock(g_pipes.mutex);
        left = g_pipes.pending.size();
      }
      REXLOG_WARN("AC6 VK pipelines: {} precreados, {} usados, {} en espera", g_pipes.built.load(), g_pipes.used.load(), left);
      REXLOG_WARN("AC6 VK lote lento: {} ms, {} órdenes; la peor {} ms (tipo {}, n.º {}); texturas {} ({:.1f} MB), "
                  "pipelines {} ({:.1f} ms); espera GPU {:.1f} ms, retirar {:.1f} ms",
                  std::chrono::duration_cast<std::chrono::milliseconds>(before - t0).count(), local.size(),
                  worst_us / 1000.0, int(worst), worst_at, g_r->tex_created - tex0,
                  (g_r->tex_uploaded_bytes - up0) / 1048576.0, g_r->pipelines_created - pipe0,
                  (g_r->pipeline_us - pus0) / 1000.0, (g_r->wait_us - wait0) / 1000.0, (g_r->retire_us - ret0) / 1000.0);
      REXLOG_WARN("AC6 VK lote lento, texturas: huella {:.1f} ms, remasterización {:.1f}, reserva {:.1f}, destilado {:.1f}, "
                  "copia {:.1f}, creación {:.1f}; huellas adelantadas {} y texturas preparadas {} en {:.1f} ms", (g_r->tex_us[0] - tus0[0]) / 1000.0, (g_r->tex_us[1] - tus0[1]) / 1000.0,
                  (g_r->tex_us[2] - tus0[2]) / 1000.0, (g_r->tex_us[3] - tus0[3]) / 1000.0,
                  (g_r->tex_us[4] - tus0[4]) / 1000.0, (g_r->tex_us[5] - tus0[5]) / 1000.0,
                  g_r->tex_prehashed - pre0, g_r->tex_prepared - prep0, prefetch_us / 1000.0);
    }
    // El procesador de órdenes no da el lote por hecho (y el juego no reescribe sus vértices)
    // hasta que el hilo de copias haya leído todo lo que se le encargó.
    g_r->copier.Wait();
    g_processed += done_here;
    { std::lock_guard lock(g_done_mutex); }
    g_done_cv.notify_all();
    const uint64_t busy = uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now() - t0).count());
    g_r->busy_us += busy;
    g_session_busy_us.fetch_add(busy, std::memory_order_relaxed);
    local.clear();
    local_payload.clear();
    MaybeReport(*g_r);
  }
}

void Destroy(Renderer& r) {
  compose::Shutdown();  // E1: antes que el dispositivo (usa sus objetos)
  StopPipelineStore();
  if (r.queue) WaitIdle(r);
  g_trash.Stop();
  if (r.device) present::Shutdown(r.device.get());
  r.crumbs.Shutdown();
  r.images.clear();
  // Pasos 12-14: todo lo creado con el dispositivo, antes que él.
  r.pipelines.clear();
  r.framebuffers.clear();
  r.resolved.clear();
  r.resolve_alternates.clear();
  r.retired_framebuffers.clear();
  r.transfer_pipelines.clear();
  r.transfer_shaders.clear();
  r.depth_pass = Renderer::DepthPass{};
  r.gamma = Renderer::GammaPass{};  // E1.1 (su búfer está mapeado: antes que el dispositivo)
  r.hud = Renderer::HudLayer{};
  r.ids = Renderer::ObjectIds{};
  r.dumps.clear();
  r.modules.clear();
  r.layout.reset();
  r.copier.Wait();  // nada escribiendo en los anillos que se liberan
  r.vertex_buffers.clear();
  r.retired.clear();
  r.staging.clear();
  r.zero_vertices.reset();
  r.textures.clear();
  r.retired_textures.clear();
  for (auto& v : r.dummy_view) v.reset();
  for (auto& t : r.dummy) t.reset();
  r.samplers.clear();
  for (auto& s : r.sets) s.reset();
  for (FrameSlot& s : r.slots) s = FrameSlot{};
  r.texture_pool.reset();  // después de todas sus texturas
  r.target_pool.reset();
  r.vertex_pool.reset();
  r.queue.reset();
  r.device.reset();
  r.iface.reset();
}

// ---------------------------------------------------------------------------------------------
// Paso 4: captura

void WriteCapture(std::string path, std::vector<Cmd> cmds, std::vector<uint32_t> payload,
                  std::vector<uint8_t> memory, std::vector<uint8_t> patches, uint32_t frames) {
  CaptureHeader h;
  h.payload_words = payload.size();
  h.frames = frames;
  h.has_memory = memory.empty() ? 0 : 1;
  h.memory_size = memory.size();
  h.cmd_count = cmds.size();
  h.scale = Scale();
  std::error_code ec;
  const std::filesystem::path fs_path = std::filesystem::u8path(path);
  if (fs_path.has_parent_path()) std::filesystem::create_directories(fs_path.parent_path(), ec);
  FILE* f = _wfopen(fs_path.c_str(), L"wb");
  bool ok = f != nullptr;
  if (ok) {
    ok = std::fwrite(&h, sizeof(h), 1, f) == 1;
    if (ok && !memory.empty()) ok = std::fwrite(memory.data(), memory.size(), 1, f) == 1;
    if (ok && !cmds.empty()) ok = std::fwrite(cmds.data(), sizeof(Cmd), cmds.size(), f) == cmds.size();
    if (ok && !payload.empty())
      ok = std::fwrite(payload.data(), 4, payload.size(), f) == payload.size();
    if (ok && !patches.empty()) ok = std::fwrite(patches.data(), 1, patches.size(), f) == patches.size();
    ok = (std::fclose(f) == 0) && ok;
  }
  if (ok)
    REXLOG_WARN("AC6 VK: captura escrita en {} ({} cuadros, {} registros, memoria {})", path,
                frames, cmds.size(), memory.empty() ? "no" : "sí");
  else
    REXLOG_ERROR("AC6 VK: no se pudo escribir la captura en {}", path);
}

// Tras encolar el fin de cuadro: empieza o termina la captura en la frontera de cuadro, para que
// la captura tenga cuadros completos.
void CaptureOnFrame() {
  GuestGate gate;
  if (!gate.open) return;
  std::lock_guard lock(g_queue_mutex);
  if (g_cap.path.empty() || g_cap.done) return;
  if (g_cap.on) {
    if (!g_cap.shadow.empty()) {
      const uint8_t* live = g_memory->physical_membase();
      auto put = [](uint32_t v) {
        const auto* b = reinterpret_cast<const uint8_t*>(&v);
        g_cap.patches.insert(g_cap.patches.end(), b, b + 4);
      };
      put(g_cap.frame_first_cmd);
      const size_t count_at = g_cap.patches.size();
      put(0);
      uint32_t pages = 0;
      for (uint32_t page = 0; page < kPhysicalMemorySize / 4096; ++page) {
        uint8_t* old = g_cap.shadow.data() + uint64_t(page) * 4096;
        const uint8_t* now = live + uint64_t(page) * 4096;
        if (!std::memcmp(old, now, 4096)) continue;
        std::memcpy(old, now, 4096);
        put(page);
        g_cap.patches.insert(g_cap.patches.end(), old, old + 4096);
        ++pages;
      }
      std::memcpy(g_cap.patches.data() + count_at, &pages, 4);
      g_cap.frame_first_cmd = uint32_t(g_cap.cmds.size());
    }
    if (++g_cap.frames < g_cap.wanted) return;
    g_cap.on = false;
    g_cap.done = true;
    g_cap_writer = std::thread(WriteCapture, g_cap.path, std::move(g_cap.cmds),
                               std::move(g_cap.payload), std::move(g_cap.memory), std::move(g_cap.patches),
                               g_cap.frames);
    g_cap.shadow = {};
    return;
  }
  ++g_cap.frame;
  const double secs =
      std::chrono::duration<double>(std::chrono::steady_clock::now() - g_cap.start_time).count();
  if (secs < REXCVAR_GET(ac6_vk_capture_start)) return;
  if (REXCVAR_GET(ac6_vk_capture_flight) && !ac6::autotest::FlyingForCaptures()) return;
  // La memoria ya está reservada y tocada (Initialize): la copia es solo el memcpy.
  if (g_cap.memory.size() == kPhysicalMemorySize)
{
    std::memcpy(g_cap.memory.data(), g_memory->physical_membase(), kPhysicalMemorySize);
    g_cap.shadow = g_cap.memory;
  }
  g_cap.on = true;
  g_force_consts = true;  // el primer draw capturado lleva las constantes completas
  REXLOG_WARN("AC6 VK: captura empezada a los {:.1f} s (cuadro {}; {} cuadros)", secs, g_cap.frame,
              g_cap.wanted);
}

// ---------------------------------------------------------------------------------------------
// Paso 4: reproducción

// Huella (FNV-1a de 64 bits) del contenido de una imagen de color; la de profundidad aún no.
std::optional<uint64_t> HashImage(Renderer& r, Image& img) {
  if (img.key.depth) return std::nullopt;
  const uint64_t size = uint64_t(img.width) * img.height * plume::RenderFormatSize(img.format);
  auto buffer = r.device->createBuffer(plume::RenderBufferDesc::ReadbackBuffer(size));
  if (!buffer) return std::nullopt;
  FrameSlot& s = r.slots[r.slot];
  Retire(r, s);
  s.list->begin();
  std::unique_ptr<plume::RenderTexture> resolved;
  const plume::RenderTexture* src = img.texture.get();
  if (img.key.samples) {
    resolved = r.device->createTexture(
        plume::RenderTextureDesc::ColorTarget(img.width, img.height, img.format));
    if (!resolved) {
      s.list->end();
      return std::nullopt;
    }
    Transition(r, img, plume::RenderTextureLayout::RESOLVE_SOURCE);
    plume::RenderTextureBarrier b(resolved.get(), plume::RenderTextureLayout::RESOLVE_DEST);
    s.list->barriers(plume::RenderBarrierStage::COPY, nullptr, 0, &b, 1);
    s.list->resolveTexture(resolved.get(), img.texture.get());
    b = plume::RenderTextureBarrier(resolved.get(), plume::RenderTextureLayout::COPY_SOURCE);
    s.list->barriers(plume::RenderBarrierStage::COPY, nullptr, 0, &b, 1);
    src = resolved.get();
  } else {
    Transition(r, img, plume::RenderTextureLayout::COPY_SOURCE);
  }
  s.list->copyTextureRegion(plume::RenderTextureCopyLocation::PlacedFootprint(
                                buffer.get(), img.format, img.width, img.height, 1, img.width),
                            plume::RenderTextureCopyLocation::Subresource(src));
  s.list->end();
  r.copier.Wait();
  const plume::RenderCommandList* lists[] = {s.list.get()};
  r.queue->executeCommandLists(lists, 1, nullptr, 0, nullptr, 0, s.fence.get());
  r.queue->waitForCommandFence(s.fence.get());
  const auto* data = static_cast<const uint8_t*>(buffer->map());
  if (!data) return std::nullopt;
  uint64_t hash = 1469598103934665603ull;
  for (uint64_t i = 0; i < size; ++i) hash = (hash ^ data[i]) * 1099511628211ull;
  buffer->unmap();
  return hash;
}

bool RunReplay(const std::string& path, rex::memory::Memory* memory) {
  const std::filesystem::path fs_path = std::filesystem::u8path(path);
  FILE* f = _wfopen(fs_path.c_str(), L"rb");
  if (!f) {
    REXLOG_ERROR("AC6 VK reproducción: no se pudo abrir {}", path);
    return false;
  }
  CaptureHeader h, expected;
  bool ok = std::fread(&h, sizeof(h), 1, f) == 1 &&
            std::memcmp(h.magic, expected.magic, sizeof(h.magic)) == 0 &&
            h.version == expected.version && h.cmd_size == sizeof(Cmd);
  if (!ok) {
    std::fclose(f);
    REXLOG_ERROR("AC6 VK reproducción: {} no es una captura de esta versión", path);
    return false;
  }
  bool memory_loaded = false;
  if (h.has_memory) {
    if (memory && memory->physical_membase() && h.memory_size == kPhysicalMemorySize) {
      memory_loaded = std::fread(memory->physical_membase(), h.memory_size, 1, f) == 1;
    } else {
      _fseeki64(f, int64_t(h.memory_size), SEEK_CUR);
    }
  }
  std::vector<Cmd> cmds(h.cmd_count);
  ok = cmds.empty() || std::fread(cmds.data(), sizeof(Cmd), cmds.size(), f) == cmds.size();
  std::vector<uint32_t> payload(h.payload_words);
  ok = ok && (payload.empty() || std::fread(payload.data(), 4, payload.size(), f) == payload.size());
  std::map<uint32_t, std::vector<std::pair<uint32_t, std::vector<uint8_t>>>> patches;
  for (uint32_t head[2]; ok && std::fread(head, 8, 1, f) == 1;) {
    auto& list = patches[head[0]];
    for (uint32_t i = 0; i < head[1]; ++i) {
      uint32_t page;
      std::vector<uint8_t> data(4096);
      if (std::fread(&page, 4, 1, f) != 1 || std::fread(data.data(), 4096, 1, f) != 1) break;
      if (page < kPhysicalMemorySize / 4096) list.emplace_back(page, std::move(data));
    }
  }
  std::fclose(f);
  if (!ok) {
    REXLOG_ERROR("AC6 VK reproducción: {} está incompleta", path);
    return false;
  }

  auto r = CreateRenderer();
  if (!r) return false;
  r->report = false;
  // Shaders: los objetos están en la memoria capturada.
  if (memory_loaded) {
    shaders::Start();
    std::set<std::pair<uint32_t, bool>> objects;
    for (const Cmd& c : cmds)
      if (c.type == CmdType::kDraw && c.payload != kNoPayload) {
        objects.emplace(payload[c.payload + kStateVertexShader], false);
        objects.emplace(payload[c.payload + kStatePixelShader], true);
      }
    uint32_t bad = 0;
    for (const auto& [object, pixel] : objects) {
      if (!object) continue;
      // Objetos en 0xA0000000-0xBFFFFFFF: la vista física desplazada da las mismas direcciones.
      const uint8_t* shifted = memory->physical_membase() - 0xA0000000ull;
      if (object < 0xA0000000u || object >= 0xC0000000u || !shaders::Submit(pixel, object, shifted)) ++bad;
    }
    shaders::WaitIdle();
    REXLOG_WARN("AC6 VK reproducción: {} shaders, {} no disponibles; {}", objects.size(), bad, shaders::Summary());
  }
  const std::string dump_dir = REXCVAR_GET(ac6_vk_replay_dump);
  uint32_t frame_marks = 0, marks_seen = 0;
  for (const Cmd& c : cmds) frame_marks += c.type == CmdType::kSwap;
  const int32_t loops = std::max(1, REXCVAR_GET(ac6_vk_replay_loops));
  const bool renderdoc =
      debug::StartCapture(r->iface.get(), fs_path.parent_path().string() + "/" +
                                              fs_path.stem().string());
  const auto t0 = std::chrono::steady_clock::now();
  for (int32_t l = 0; l < loops; ++l)
    for (const Cmd& c : cmds) {
      if (memory_loaded)
        if (const auto it = patches.find(uint32_t(&c - cmds.data())); it != patches.end())
          for (const auto& [page, data] : it->second)
            std::memcpy(memory->physical_membase() + uint64_t(page) * 4096, data.data(), 4096);
      Process(*r, c, payload.data());
      if (c.type == CmdType::kSwap && ++marks_seen == frame_marks * loops - 1 && !dump_dir.empty()) {
        r->trace = true;
        r->trace_dir = dump_dir;
        r->trace_log = "  (inicio)\n";
      }
    }
  r->trace = false;
  for (uint32_t i = 0; i < kFrameSlots + 1; ++i) {  // deja salir los volcados pendientes
    if (!r->recording) BeginFrame(*r);
    EndFrame(*r);
  }
  if (!r->trace_log.empty() && !dump_dir.empty()) {
    std::error_code tec;
    std::filesystem::create_directories(std::filesystem::u8path(dump_dir), tec);
    if (FILE* tf = _wfopen((std::filesystem::u8path(dump_dir) / "traza.txt").c_str(), L"wb")) {
      std::fwrite(r->trace_log.data(), 1, r->trace_log.size(), tf);
      std::fclose(tf);
    }
  }
  WaitIdle(*r);
  const bool renderdoc_ok = renderdoc && debug::EndCapture(r->iface.get());
  const double wall_ms =
      std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();

  const double frames = std::max<double>(1, double(r->frames));
  std::string report = fmt::format(
      "Reproducción de {}\n"
      "Captura: {} cuadros, {} registros, memoria {} ({}), escala {:.2f} (ahora {:.2f})\n"
      "Reproducido {} vez/veces: {} cuadros en {:.1f} ms ({:.3f} ms de CPU por cuadro); "
      "GPU {:.3f} ms de media, {:.3f} máx\n"
      "Por cuadro: {:.1f} enlaces, {:.1f} borrados de color, {:.1f} de Z/stencil ({:.1f} por "
      "rectángulos), {:.1f} resolves ({:.1f} con borrado), {:.1f} copias, {:.1f} ahorradas\n"
      "Imágenes: {} ({:.1f} MB)\n"
      "Ganchos por cuadro: {}\n"
      "Estado por draw: {}\n"
      "Depuración: {}; RenderDoc {}\n{}\n",
      path, h.frames, h.cmd_count, h.has_memory ? "sí" : "no",
      memory_loaded ? "cargada" : "no cargada", h.scale, Scale(), loops, r->frames, wall_ms,
      wall_ms / frames, r->gpu_samples ? r->gpu_ms_sum / double(r->gpu_samples) : 0.0,
      r->gpu_ms_max, r->binds / frames, r->color_clears / frames, r->depth_clears / frames,
      r->rect_clears / frames, r->resolves / frames, r->resolve_clears / frames, r->copies / frames,
      r->copies_saved / frames, r->images.size(), double(r->image_bytes) / (1024.0 * 1024.0),
      HookSummary(*r, frames), StateSummary(*r, frames), debug::Summary(),
      renderdoc_ok ? "captura escrita junto a la captura" : (renderdoc ? "falló" : "no cargado"),
      r->crumbs.Report());
  for (auto& img : r->images) {
    const auto hash = HashImage(*r, *img);
    report += fmt::format("{:<28} {:>5}x{:<5} {}\n", Describe(img->key), img->width, img->height,
                          hash ? fmt::format("{:016X}", *hash) : std::string("(sin huella)"));
  }
  Destroy(*r);

  const std::string out_path = path + ".informe.txt";
  if (FILE* o = _wfopen(std::filesystem::u8path(out_path).c_str(), L"wb")) {
    std::fwrite(report.data(), 1, report.size(), o);
    std::fclose(o);
  }
  REXLOG_WARN("AC6 VK reproducción: {} cuadros en {:.1f} ms; {}; informe en {}", r->frames,
              wall_ms, debug::Summary(), out_path);
  return debug::Errors() == 0;
}

namespace {
// Reservas al arrancar según el equipo (-1 = automático): más VRAM, más margen para texturas y destinos de render
// sin tener que crecer en vuelo; la memoria de vértices (montón de subida, en RAM o BAR) según la RAM de la PC.
struct Reserves {
  int textures, targets, vertices, cache_mb;
  uint64_t tex_keep, vb_keep;
};
Reserves AutoReserves(const plume::RenderDevice& device) {
  const uint64_t vram_mb = device.getDescription().dedicatedVideoMemory >> 20;
  MEMORYSTATUSEX ms{sizeof(ms)};
  const uint64_t ram_mb = GlobalMemoryStatusEx(&ms) ? ms.ullTotalPhys >> 20 : 8192;
  Reserves r;
  r.textures = vram_mb >= 7680 ? 1024 : vram_mb >= 5632 ? 768 : vram_mb >= 3584 ? 512 : 256;
  r.targets = vram_mb >= 7680 ? 768 : vram_mb >= 3584 ? 512 : 256;
  r.vertices = ram_mb >= 15360 ? 256 : ram_mb >= 7680 ? 128 : 64;
  // Caché de texturas: hasta ~40 % de la VRAM; con tarjetas de 6 GB o más, las texturas sin usar se guardan
  // 10 minutos (36000 cuadros) en vez de 10 s. Con 16 GB de RAM o más, igual los búferes de vértices.
  r.cache_mb = vram_mb >= 7680 ? 3072 : vram_mb >= 5632 ? 2048 : vram_mb >= 3584 ? 1024 : 512;
  r.tex_keep = vram_mb >= 5632 ? 36000 : vram_mb >= 3584 ? 7200 : 600;
  r.vb_keep = ram_mb >= 15360 ? 36000 : ram_mb >= 7680 ? 7200 : 600;
  auto pick = [](int asked, int automatic) { return asked >= 0 ? asked : automatic; };
  r.textures = pick(REXCVAR_GET(ac6_vk_texture_reserve_mb), r.textures);
  r.targets = pick(REXCVAR_GET(ac6_vk_target_reserve_mb), r.targets);
  r.vertices = pick(REXCVAR_GET(ac6_vk_vertex_reserve_mb), r.vertices);
  REXLOG_WARN("AC6 VK: equipo con {} MB de VRAM y {} MB de RAM; reservas: texturas {} MB, destinos {} MB, vértices {} MB; "
              "caché de texturas {} MB ({} cuadros sin usar), vértices {} cuadros",
              vram_mb, ram_mb, r.textures, r.targets, r.vertices, r.cache_mb, r.tex_keep, r.vb_keep);
  return r;
}
}  // namespace

std::unique_ptr<Renderer> CreateRenderer() {
  // Dispositivo propio de plume, independiente del backend gráfico del SDK.
  auto r = std::make_unique<Renderer>();
  r->owner.fill(~0u);
  debug::Configure();  // validación y RenderDoc: antes de crear la instancia
  upscalers::PrepareInstance();  // E4: extensiones de DLSS/XeSS (solo si se eligió uno)
  r->iface = plume::CreateVulkanInterface();
  if (r->iface) {
    upscalers::PrepareDevice(r->iface.get());
    r->device = r->iface->createDevice();
  }
  if (r->device) {
    r->queue = r->device->createCommandQueue(plume::RenderCommandListType::DIRECT);
    r->gpu_upload = REXCVAR_GET(ac6_vk_vram_vertices) && plume::ac6HasResizableBar(r->device.get());
    r->copy_vertices_async = REXCVAR_GET(ac6_vk_async_vertices);
    LoadPipelineCache(*r);
  }
  if (!r->queue) {
    REXLOG_ERROR("AC6 VK: plume no pudo crear el dispositivo del renderer propio");
    Destroy(*r);
    return nullptr;
  }
  // Paso 13: conjuntos de descriptores sin límite y texturas negras en el índice 0.
  {
    const plume::RenderDescriptorRange tex(plume::RenderDescriptorRangeType::TEXTURE, 0, kTextureDescriptors);
    const plume::RenderDescriptorRange smp(plume::RenderDescriptorRangeType::SAMPLER, 0, kSamplerDescriptors);
    for (uint32_t d = 0; d < kTexDims; ++d)
      r->sets[d] = r->device->createDescriptorSet(plume::RenderDescriptorSetDesc(&tex, 1, true, kTextureDescriptors));
    r->sets[kTexDims] = r->device->createDescriptorSet(plume::RenderDescriptorSetDesc(&smp, 1, true, kSamplerDescriptors));
    bool ok = r->sets[0] && r->sets[1] && r->sets[2] && r->sets[3];
    for (uint32_t d = 0; ok && d < kTexDims; ++d) {
      auto desc = d == 1 ? plume::RenderTextureDesc::Texture3D(1, 1, 1, 1, plume::RenderFormat::R8G8B8A8_UNORM)
                         : plume::RenderTextureDesc::Texture2D(1, 1, 1, plume::RenderFormat::R8G8B8A8_UNORM);
      if (d == 2) {
        desc.arraySize = 6;
        desc.flags = plume::RenderTextureFlag::CUBE;
      }
      r->dummy[d] = r->device->createTexture(desc);
      ok = r->dummy[d] != nullptr;
      if (!ok) break;
      plume::RenderTextureViewDesc vd = d == 0 ? plume::RenderTextureViewDesc::Texture2D(plume::RenderFormat::R8G8B8A8_UNORM)
                                      : d == 1 ? plume::RenderTextureViewDesc::Texture3D(plume::RenderFormat::R8G8B8A8_UNORM)
                                               : plume::RenderTextureViewDesc::TextureCube(plume::RenderFormat::R8G8B8A8_UNORM);
      r->dummy_view[d] = r->dummy[d]->createTextureView(vd);
      // Con un solo descriptor válido basta: los demás índices libres no se leen.
      r->sets[d]->setTexture(0, r->dummy[d].get(), plume::RenderTextureLayout::SHADER_READ, r->dummy_view[d].get());
      for (uint32_t i = kTextureDescriptors - 1; i >= 1; --i) r->free_descriptors[d].push_back(i);
    }
    const Reserves reserves = ok ? AutoReserves(*r->device) : Reserves{};
    if (ok) {
      r->tex_cache_budget = uint64_t(reserves.cache_mb) << 20;
      r->cache_keep_frames = reserves.tex_keep;
      r->vb_keep_frames = reserves.vb_keep;
    }
    if (ok && reserves.textures > 0) {
      // Los bloques mínimos se reservan ahora, en el arranque (256 MB cada uno, el tamaño de bloque de VMA).
      plume::RenderPoolDesc pd;
      pd.heapType = plume::RenderHeapType::DEFAULT;
      pd.minBlockCount = uint32_t((reserves.textures + 255) / 256);
      pd.blockSize = 256ull << 20;  // como en los destinos: nada de memoria dedicada por textura
      const auto p0 = std::chrono::steady_clock::now();
      r->texture_pool = r->device->createPool(pd);
      REXLOG_WARN("AC6 VK: {} MB de memoria de vídeo reservados para texturas en {:.1f} ms{}", pd.minBlockCount * 256,
                  std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - p0).count(),
                  r->texture_pool ? "" : " (falló: sin reserva)");
    }
    if (ok && reserves.targets > 0) {
      plume::RenderPoolDesc pd;
      pd.heapType = plume::RenderHeapType::DEFAULT;
      pd.minBlockCount = uint32_t((reserves.targets + 255) / 256);
      // Tamaño de bloque explícito: sin él, VMA da memoria dedicada (una reserva nueva en el driver, ~130 ms) a cada
      // imagen para la que el driver la prefiere, que son casi todos los destinos de render; la reserva acababa con
      // 30 bloques y 108 MB usados, y el tirón al empezar a volar era la imagen de 640x360 (15/12/2026). Un destino
      // de más de 256 MB no cabe y CreateTargetTexture lo crea aparte.
      pd.blockSize = 256ull << 20;
      const auto p0 = std::chrono::steady_clock::now();
      r->target_pool = r->device->createPool(pd);
      REXLOG_WARN("AC6 VK: {} MB de memoria de vídeo reservados para destinos de render en {:.1f} ms{}",
                  pd.minBlockCount * 256,
                  std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - p0).count(),
                  r->target_pool ? "" : " (falló: sin reserva)");
    }
    if (ok && reserves.vertices > 0) {
      plume::RenderPoolDesc pd;
      pd.heapType = plume::RenderHeapType::UPLOAD;
      pd.blockSize = 64ull << 20;
      pd.minBlockCount = uint32_t((reserves.vertices + 63) / 64);
      const auto p0 = std::chrono::steady_clock::now();
      r->vertex_pool = r->device->createPool(pd);
      REXLOG_WARN("AC6 VK: {} MB de memoria reservados para vértices en {:.1f} ms{}", pd.minBlockCount * 64,
                  std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - p0).count(),
                  r->vertex_pool ? "" : " (falló: sin reserva)");
    }    if (ok) {
      plume::RenderSamplerDesc sd;
      r->samplers.push_back(r->device->createSampler(sd));
      if (r->samplers[0]) r->sets[kTexDims]->setSampler(0, r->samplers[0].get());
      r->sampler_index[~0ull] = 0;
    } else {
      REXLOG_WARN("AC6 VK: sin conjuntos de descriptores para texturas");
      for (auto& set : r->sets) set.reset();
    }
    // Paso 14: layout de los pipelines (constantes push con las 3 direcciones y los 4 conjuntos).
    if (ok) {
      const plume::RenderPushConstantRange push(0, 0, 0, 24, plume::RenderShaderStageFlag::VERTEX | plume::RenderShaderStageFlag::PIXEL);
      const plume::RenderDescriptorSetDesc set_descs[4] = {
          plume::RenderDescriptorSetDesc(&tex, 1, true, kTextureDescriptors),
          plume::RenderDescriptorSetDesc(&tex, 1, true, kTextureDescriptors),
          plume::RenderDescriptorSetDesc(&tex, 1, true, kTextureDescriptors),
          plume::RenderDescriptorSetDesc(&smp, 1, true, kSamplerDescriptors)};
      r->layout = r->device->createPipelineLayout(plume::RenderPipelineLayoutDesc(&push, 1, set_descs, 4, false, true));
    }
  }
  for (FrameSlot& s : r->slots) {
    s.list = r->queue->createCommandList();
    s.fence = r->device->createCommandFence();
    s.queries = r->device->createQueryPool(PassTimes() ? kPassQueries : 2);
    s.consts = r->device->createBuffer(plume::RenderBufferDesc::UploadBuffer(
        kConstRing, plume::RenderBufferFlag::DEVICE_ADDRESSABLE));
    if (s.consts) {
      s.consts_map = static_cast<uint8_t*>(s.consts->map());
      s.consts_addr = s.consts->getDeviceAddress();
    }
    s.indices = r->device->createBuffer(
        plume::RenderBufferDesc::UploadBuffer(kIndexRing, plume::RenderBufferFlag::INDEX));
    if (s.indices) s.indices_map = static_cast<uint8_t*>(s.indices->map());
    s.vertices = r->device->createBuffer(
        plume::RenderBufferDesc::UploadBuffer(kVertexRing, plume::RenderBufferFlag::VERTEX | plume::RenderBufferFlag::DEVICE_ADDRESSABLE));
    if (s.vertices) s.vertices_map = static_cast<uint8_t*>(s.vertices->map());
    if (!s.list || !s.fence || !s.queries || !s.consts_map || !s.consts_addr) {
      REXLOG_ERROR("AC6 VK: no se pudieron crear los recursos del renderer");
      Destroy(*r);
      return nullptr;
    }
  }
  // D24S8 no es obligatorio en Vulkan (AMD no lo tiene): en ese caso, D32S8.
  if (!r->device->getSampleCountsSupported(plume::RenderFormat::D24_UNORM_S8_UINT))
    r->d24s8 = plume::RenderFormat::D32_FLOAT_S8_UINT;
  const bool crumbs = r->crumbs.Init(r->device.get(), kFrameSlots);
  REXLOG_WARN("AC6 VK: dispositivo plume listo; marcas de GPU {}; {}", crumbs ? "sí" : "no",
              debug::Summary());
  return r;
}

}  // namespace ac6::vk::detail

namespace ac6::vk {
using namespace detail;

// E1: el dispositivo del renderer, para la composición (ac6_vk_compose.cpp).
plume::RenderDevice* PlumeDevice() { return g_r && g_r->device ? g_r->device.get() : nullptr; }


void Initialize(rex::graphics::GraphicsSystem*, rex::memory::Memory* memory) {
  ProbeBase();
  g_memory = memory;
  // Panorámica (ac6_widescreen): antes la arrancaba el motor D3D12 (quitado el 29/11/2026) y desde entonces no se
  // llamaba. Sin la opción, su hilo solo mira el modo de juego cada 250 ms.
  ac6::WidescreenInit(memory);
  const std::string replay = REXCVAR_GET(ac6_vk_replay);
  if (!replay.empty()) {
    // El juego aún no ha arrancado: se reproduce la captura y se sale.
    const bool ok = RunReplay(replay, memory);
    rex::ShutdownLogging();
    std::_Exit(ok ? 0 : 1);
  }
  const std::string mode = REXCVAR_GET(ac6_vk_renderer);
  if (mode == "off" || mode.empty()) return;
  if (mode != "sombra" && mode != "presenta" && mode != "todo") {
    REXLOG_WARN("AC6 VK: modo '{}' desconocido (sombra, presenta o todo)", mode);
    return;
  }
  auto r = CreateRenderer();
  if (!r) return;
  const auto& d = r->device->getDescription();
  REXLOG_WARN("AC6 VK: renderer propio en modo {} sobre plume ({}, {} MB)", mode, d.name,
              d.dedicatedVideoMemory / (1024 * 1024));
  {
    std::lock_guard lock(g_queue_mutex);
    g_cap = CaptureState{};
    g_cap.path = REXCVAR_GET(ac6_vk_capture);
    g_cap.wanted = uint32_t(std::max(1, REXCVAR_GET(ac6_vk_capture_frames)));
    g_cap.start_time = std::chrono::steady_clock::now();
    if (!g_cap.path.empty()) {
      g_cap.cmds.reserve(65536);
      if (REXCVAR_GET(ac6_vk_capture_memory) && memory && memory->physical_membase())
        g_cap.memory.assign(kPhysicalMemorySize, 0);  // reservada y tocada ya, sin tirón después
    }
  }
  // La precarga del compilador solo lee shaders ya traducidos del pack: sin traductor (DXC) ni sus hilos, salvo
  // que traiga los shaders sacados del disco (ac6_vk_shader_blobs): entonces los traduce antes de los pipelines.
  if (!REXCVAR_GET(ac6_vk_pipelines_only) || !REXCVAR_GET(ac6_vk_shader_blobs).empty()) shaders::Start();
  if (REXCVAR_GET(ac6_vk_pipelines_only) && !REXCVAR_GET(ac6_vk_shader_blobs).empty())
    shaders::TranslateBlobs(std::filesystem::u8path(REXCVAR_GET(ac6_vk_shader_blobs)));
  StartPipelineStore(*r);
  if (REXCVAR_GET(ac6_vk_pipelines_only)) PipelinesOnlyAndExit(*r);
  // Subida de texturas: al entrar en escena llegan unos 140 MB de golpe; la memoria se reserva y se toca ya.
  for (int i = 0; i < 9 && g_replaces; ++i) {
    StagingChunk c;
    c.size = 16ull << 20;
    c.buffer = r->device->createBuffer(plume::RenderBufferDesc::UploadBuffer(c.size));
    c.map = c.buffer ? static_cast<uint8_t*>(c.buffer->map()) : nullptr;
    if (!c.map) break;
    std::memset(c.map, 0, c.size);
    r->staging.push_back(std::move(c));
  }
  // Pases propios listos antes de que hagan falta (los de transferencia, a la caché en disco).
  PrepareDepthPass(*r);
  std::thread([] {
    for (int i = 0; i < 8; ++i) {
      std::vector<uint32_t> spirv;
      std::string errors;
      shaders::CompileHlsl(TransferHlsl(i & 1, i & 2, i & 4), true, spirv, errors);
    }
  }).detach();
  if (REXCVAR_GET(ac6_precache_only)) std::thread(PrecacheAndExit).detach();
  r->checker.Start();  // hilos de ayuda ya creados: ver Checker::Start
  r->copier.Start();
  g_r = r.release();
  g_stop = false;
  g_thread = std::thread(ThreadMain);
  g_presenting = mode != "sombra";
  g_replaces = mode == "todo";
  rex::graphics::ac6_wait_recorded = &WaitRecorded;
  rex::graphics::ac6_replaces_gpu = &ReplacesGpu;
  g_active.store(true, std::memory_order_release);
}

void CloseGuestGate() {
  detail::g_guest_closing.store(true, std::memory_order_release);
  {
    std::lock_guard lock(g_queue_mutex);
  }
  g_space_cv.notify_all();
  const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(500);
  while (detail::g_guest_inside.load(std::memory_order_acquire) > 0 && std::chrono::steady_clock::now() < until)
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
}

void Shutdown() {
  if (!g_active.exchange(false)) return;
  {
    std::lock_guard lock(g_queue_mutex);
    g_stop = true;
  }
  g_queue_cv.notify_one();
  g_space_cv.notify_all();
  ac6::autotest::ShutdownStep("renderer: hilo de grabación");
  if (g_thread.joinable()) g_thread.join();
  ac6::autotest::ShutdownStep("renderer: hilo de capturas de vídeo");
  if (g_cap_writer.joinable()) g_cap_writer.join();
  ac6::autotest::ShutdownStep("renderer: traductor de shaders");
  shaders::Stop();
  if (g_r->recording) g_r->List().end();
  ac6::autotest::ShutdownStep("renderer: caché de pipelines");
  StopPipelineStore();
  SavePipelineCache(g_r->device.get(), true);
  ac6::autotest::ShutdownStep("renderer: dispositivo");
  Destroy(*g_r);
  REXLOG_WARN("AC6 VK: renderer propio cerrado; {}", debug::Summary());
  delete g_r;
  g_r = nullptr;
}

bool Replaces() { return g_replaces; }
bool Active() { return g_active.load(std::memory_order_acquire); }

// Paso 9: pone en `consts` (big-endian, como el dispositivo) las constantes literales del objeto
// shader, igual que 0x821ED020 al enlazarlo (ver ac6_native_state.h).
void ApplyLiterals(const uint8_t* base, uint32_t object, uint32_t header_offset,
                   uint32_t literal_base_offset, uint32_t* consts) {
  if (!object) return;
  const uint32_t header = object + header_offset;
  const uint32_t rel = U32(base, header + 20);
  if (!rel) return;
  const uint32_t table = header + rel;
  const uint32_t literal_base = U32(base, object + literal_base_offset);
  const uint32_t bytes = U32(base, table + 16);
  if (bytes > 0x1000) return;
  for (uint32_t at = table + 20; at + 8 <= table + 20 + bytes; at += 8) {
    const uint32_t first = (U32(base, at) >> 16) * 4, words = U32(base, at) & 0xFFFF;
    const uint32_t offset = U32(base, at + 4);
    if (!words) break;
    for (uint32_t k = 0; k < words && first + k < kConstWords; ++k)
      std::memcpy(&consts[first + k], base + literal_base + offset + 4 * k, 4);
  }
}

// Constantes ALU del último draw encolado (para mandarlas solo si cambian).
std::array<uint32_t, kConstWords> g_last_consts;
bool g_have_last_consts = false;

// Constantes ALU tal como las ve la GPU: el juego y D3D escriben parte con paquetes PM4
// SET_CONSTANT directamente en el búfer de comandos, sin pasar por la sombra del dispositivo.
// Se guardan en big-endian (como la sombra); los cambios de la sombra también se aplican.
std::array<uint32_t, kConstWords> g_gpu_consts{};
std::array<uint32_t, kConstWords> g_prev_shadow{};
bool g_gpu_consts_touched = false;
bool g_have_gpu_consts = false;
uint32_t g_pm4_cursor = 0;

void Pm4Reg(uint32_t reg, uint32_t value_be) {
  if (reg >= 0x4000 && reg < 0x4000 + kConstWords) {
    if (g_gpu_consts[reg - 0x4000] != value_be) g_gpu_consts_touched = true;
    g_gpu_consts[reg - 0x4000] = value_be;
    g_pm4_consts.fetch_add(1, std::memory_order_relaxed);
  }
}

// Recorre los paquetes PM4 escritos desde el draw anterior. El cursor (device+48, preincremento)
// puede quedar en mitad de un paquete, así que se lleva una posición propia alineada a paquetes
// y un paquete a medio escribir se deja para el siguiente draw.
uint32_t g_pm4_parse = 0;


void ScanPm4(uint32_t device, const uint8_t* base) {
  const uint32_t end = U32(base, device + 48) + 4;  // primera palabra aún sin escribir
  if (!g_pm4_parse || g_pm4_parse > end || end - g_pm4_parse > 0x100000) {
    if (g_pm4_parse) g_pm4_misses.fetch_add(1, std::memory_order_relaxed);
    g_pm4_parse = end;  // otro segmento: se sigue desde aquí
    return;
  }
  uint32_t at = g_pm4_parse;
  while (at < end) {
    const uint32_t h = U32(base, at);
    const uint32_t type = h >> 30;
    uint32_t size;
    if (type == 0) {
      const uint32_t reg = h & 0x7FFF;
      size = 1 + ((h >> 16) & 0x3FFF) + 1;
      if (reg >= 0x6000 || size > 0x900) { g_pm4_bad.fetch_add(1); at += 4; continue; }
    } else if (type == 2) {
      size = 1;
    } else if (type == 3) {
      size = 1 + ((h >> 16) & 0x3FFF) + 1;
      if (size > 0x900 || (h & 0xFF)) { g_pm4_bad.fetch_add(1); at += 4; continue; }
    } else {
      size = 3;
    }
    if (at + 4 * size > end) break;  // aún incompleto
    if (type == 0) {
      const uint32_t n = size - 1, reg = h & 0x7FFF;
      const bool one = (h >> 15) & 1;
      g_pm4_t0.fetch_add(1, std::memory_order_relaxed);
      if (reg >= 0x4000 && reg < 0x4800) g_pm4_t0_alu.fetch_add(1, std::memory_order_relaxed);
      for (uint32_t i = 0; i < n; ++i) {
        uint32_t v;
        std::memcpy(&v, base + at + 4 + 4 * i, 4);
        Pm4Reg(one ? reg : reg + i, v);
      }
    } else if (type == 1) {
      uint32_t v;
      std::memcpy(&v, base + at + 4, 4);
      Pm4Reg(h & 0x7FF, v);
      std::memcpy(&v, base + at + 8, 4);
      Pm4Reg((h >> 11) & 0x7FF, v);
    } else if (type == 3) {
      const uint32_t op = (h >> 8) & 0x7F;
      g_pm4_ops[op].fetch_add(1, std::memory_order_relaxed);
      if (op == 0x2D && size >= 3) {
        const uint32_t w = U32(base, at + 4);
        g_pm4_ctypes[(w >> 16) & 7].fetch_add(1, std::memory_order_relaxed);
        const uint32_t kind = (w >> 16) & 0xFF, index = w & 0x7FF;
        for (uint32_t i = 0; i + 2 < size; ++i) {
          uint32_t v;
          std::memcpy(&v, base + at + 8 + 4 * i, 4);
          if (kind == 0) Pm4Reg(0x4000 + index + i, v);       // ALU
          else if (kind == 4) Pm4Reg(0x2000 + index + i, v);  // registros
        }
      }
    }
    at += 4 * size;
  }
  g_pm4_parse = at;
}

// Microcódigo del VS que D3D copió, ya parcheado, al anillo (hilo del juego).
std::vector<uint32_t> g_inline_vs;
uint32_t g_inline_vs_object = 0;

void OnVsLoad(uint32_t header) {
  if (header && header - native::kVsHeader == g_inline_vs_object) g_inline_vs_object = 0;
}

void OnVsInline(uint32_t object, uint32_t code, uint32_t bytes, const uint8_t* base) {
  if (!Active() || !object || !code || !bytes || bytes > 0x8000) return;
  g_inline_vs.resize(bytes / 4);
  std::memcpy(g_inline_vs.data(), base + code, g_inline_vs.size() * 4);
  g_inline_vs_object = object;
}

void OnDraw(uint32_t device, uint32_t prim, bool indexed, uint32_t start, uint32_t count,
            const uint8_t* base, int32_t base_vertex, const uint8_t* inline_vertices, uint32_t inline_bytes) {
  if (!Active() || !device) return;
  g_draws.fetch_add(1, std::memory_order_relaxed);
  Cmd c{CmdType::kBind};
  ReadBound(device, base, c);
  bool same = g_have_last_bind && c.mask == g_last_bind.mask;
  for (uint32_t i = 0; same && i < 5; ++i)
    if ((c.mask >> i) & 1) same = c.keys[i] == g_last_bind.keys[i];
  if (!same) {
    g_last_bind = c;
    g_have_last_bind = true;
    Push(c);
  }

  // Instantánea: copias en bloque sin intercambiar bytes (eso lo hace el hilo de grabación).
  static std::vector<uint32_t> state;
  state.resize(kStateWords);
  const uint32_t vs = U32(base, device + native::kDevVertexShader);
  const uint32_t ps = U32(base, device + native::kDevPixelShader);
  const uint32_t ib = U32(base, device + native::kDevIndexBuffer);
  state[kStateVertexShader] = vs;
  state[kStatePixelShader] = ps;
  const bool inline_vs = vs && vs == g_inline_vs_object;
  state[kStateVsCodeWords] = inline_vs ? uint32_t(g_inline_vs.size()) : 0;
  state[kStateInlineWords] = inline_vertices ? inline_bytes / 4 : 0;
  state[kStateIndexBuffer] = ib;
  state[kStateIndex32] = indexed && ib ? U32(base, ib) >> 31 : 0;
  state[kStateIndexAddress] =
      indexed && ib ? native::GpuPhysical(U32(base, ib + native::kIndexBufferData)) : 0;
  uint32_t at = kStateRegs;
  for (const native::RegBlock& b : native::kRegBlocks) {
    std::memcpy(&state[at], base + device + b.offset, 4 * b.count);
    at += b.count;
  }
  std::memcpy(&state[kStateFetch], base + device + native::kFetchConstants.offset,
              4 * native::kFetchConstants.count);
  std::memcpy(&state[kStateBoolLoop], base + device + kDevBoolLoop, 4 * kBoolLoopWords);
  // Constantes: se comparan por bloques de 64 bytes con la sombra anterior; casi siempre cambian
  // pocos, así que no se copian los 8 KB en cada draw.
  const uint8_t* const shadow = base + device + native::kAluConstants.offset;
  static uint32_t last_vs = 0, last_ps = 0;
  bool touched = false;
  if (!g_have_gpu_consts) {
    std::memcpy(g_gpu_consts.data(), shadow, 4 * kConstWords);
    std::memcpy(g_prev_shadow.data(), shadow, 4 * kConstWords);
    g_have_gpu_consts = touched = true;
  } else {
    for (uint32_t b = 0; b < kConstWords; b += 16) {
      uint32_t words[16];
      std::memcpy(words, shadow + 4 * b, 64);
      if (std::memcmp(words, &g_prev_shadow[b], 64) == 0) continue;
      for (uint32_t i = 0; i < 16; ++i)
        if (words[i] != g_prev_shadow[b + i]) g_gpu_consts[b + i] = words[i];
      std::memcpy(&g_prev_shadow[b], words, 64);
      touched = true;
    }
  }
  if (REXCVAR_GET(ac6_vk_pm4_consts)) ScanPm4(device, base);
  touched |= std::exchange(g_gpu_consts_touched, false);
  const bool force = g_force_consts.exchange(false, std::memory_order_relaxed) || !g_have_last_consts;
  static std::array<uint32_t, kConstWords> consts;
  // Diferencias con el último draw encolado: máscara de bloques y los bloques cambiados.
  static std::array<uint32_t, kConstMaskWords + kConstWords> delta;
  uint32_t delta_words = 0;
  if (touched || force || vs != last_vs || ps != last_ps) {
    consts = g_gpu_consts;
    ApplyLiterals(base, vs, native::kVsHeader, native::kVsLiteralBase, consts.data());
    ApplyLiterals(base, ps, native::kPsHeader, native::kPsLiteralBase, consts.data());
    uint32_t* out = delta.data() + kConstMaskWords;
    std::fill_n(delta.data(), kConstMaskWords, 0u);
    for (uint32_t b = 0; b < kConstBlocks; ++b) {
      const uint32_t at = b * kConstBlockWords;
      if (!force && std::memcmp(&consts[at], &g_last_consts[at], 4 * kConstBlockWords) == 0) continue;
      delta[b / 32] |= 1u << (b % 32);
      std::memcpy(out, &consts[at], 4 * kConstBlockWords);
      std::memcpy(&g_last_consts[at], &consts[at], 4 * kConstBlockWords);
      out += kConstBlockWords;
    }
    delta_words = uint32_t(out - delta.data());
    if (delta_words == kConstMaskWords) delta_words = 0;  // nada cambió
    else g_have_last_consts = true;
    last_vs = vs;
    last_ps = ps;
  }
  const bool changed = delta_words != 0;
  Cmd d{CmdType::kDraw};
  d.a = prim;
  d.b = count;
  d.c = start;
  d.flags = indexed;
  d.base_vertex = base_vertex;
  if (inline_vs) state.insert(state.end(), g_inline_vs.begin(), g_inline_vs.end());
  if (inline_vertices) {
    const size_t k = state.size();
    state.resize(k + inline_bytes / 4);
    std::memcpy(&state[k], inline_vertices, inline_bytes / 4 * 4);
  }
  Push(d, state.data(), uint32_t(state.size()), changed ? delta.data() : nullptr, delta_words);
}

void ReadVector4(const uint8_t* base, uint32_t address, Cmd& c);
void OnClearF(uint32_t device, uint32_t flags, uint32_t rect, uint32_t color4, float z, uint32_t stencil,
              const uint8_t* base) {
  if (!Active() || !device) return;
  Cmd c{CmdType::kClear};
  ReadBound(device, base, c);
  c.rect_count = rect ? 1 : 0;
  for (uint32_t j = 0; rect && j < 4; ++j) c.rects[0][j] = int32_t(U32(base, rect + 4 * j));
  c.flags = flags;
  if (color4) ReadVector4(base, color4, c);
  c.z = z;
  c.stencil = stencil;
  Push(c);
  g_have_last_bind = false;
}

void OnClear(uint32_t device, uint32_t rect_count, uint32_t rects, uint32_t flags, uint32_t color,
             float z, uint32_t stencil, const uint8_t* base) {
  if (!Active() || !device) return;
  Cmd c{CmdType::kClear};
  ReadBound(device, base, c);
  c.rect_count = rects ? std::min(rect_count, kMaxClearRects) : 0;
  for (uint32_t i = 0; i < c.rect_count; ++i)
    for (uint32_t j = 0; j < 4; ++j) c.rects[i][j] = int32_t(U32(base, rects + 16 * i + 4 * j));
  c.flags = flags;
  c.color = color;
  c.z = z;
  c.stencil = stencil;
  Push(c);
  g_have_last_bind = false;  // tras el borrado, el siguiente draw vuelve a contar como enlace
}

// Lee un D3DVECTOR4 del invitado (big-endian) como color de borrado.
void ReadVector4(const uint8_t* base, uint32_t address, Cmd& c) {
  if (!address) return;
  for (uint32_t i = 0; i < 4; ++i) c.fcolor[i] = std::bit_cast<float>(U32(base, address + 4 * i));
  c.float_color = 1;
}

void ReadFetch(const uint8_t* base, uint32_t texture, Cmd& c) {
  if (!texture) return;
  for (uint32_t i = 0; i < 6; ++i) c.fetch[i] = U32(base, texture + 0x1C + 4 * i);
}

void OnResolve(uint32_t device, uint32_t flags, uint32_t source_rect, uint32_t dest_texture,
               uint32_t dest_point, uint32_t dest_level, uint32_t dest_slice, uint32_t clear_color,
               float z, uint32_t stencil, const uint8_t* base) {
  if (!Active() || !device) return;
  Cmd c{CmdType::kResolve};
  ReadBound(device, base, c);
  c.flags = flags;
  c.a = dest_texture;
  ReadFetch(base, dest_texture, c);
  c.dest_level = dest_level;
  c.dest_slice = dest_slice;
  if (dest_point) {
    c.dest_x = int32_t(U32(base, dest_point));
    c.dest_y = int32_t(U32(base, dest_point + 4));
  }
  if (source_rect) {
    c.rect_count = 1;
    for (uint32_t j = 0; j < 4; ++j) c.rects[0][j] = int32_t(U32(base, source_rect + 4 * j));
  }
  if (flags & 0x300) {
    ReadVector4(base, clear_color, c);
    c.z = z;
    c.stencil = stencil;
  }
  Push(c);
  g_have_last_bind = false;
}

void OnFrameEnd() {
  if (!Active()) return;
  Push(Cmd{CmdType::kFrame});
  if (!g_swap_seen.load(std::memory_order_relaxed)) CaptureOnFrame();
}

// ---------------------------------------------------------------------------------------------
// Paso 7: ganchos restantes

std::atomic<int64_t> g_wait_recorded_us{0};  // lo que esperó el juego al hilo de grabación

// Tirones: si el hilo de render del juego estuvo calculando, esperando a la grabación o parado por otra cosa.
void ReportSlowSwap() {
  uint32_t wait_n = 0, wait_obj = 0, wait_lr = 0;
  double wait_total = 0, wait_max = 0;
  const char* wait_what = "";
  rex::kernel::xboxkrnl::Ac6TakeThreadWaits(wait_n, wait_total, wait_max, wait_what, wait_obj, wait_lr);
  uint64_t gpu_sleep_us = 0;
  uint32_t gpu_sleep_n = 0;
  Ac6TakeGpuWait(gpu_sleep_us, gpu_sleep_n);
  // Reparto del sistema entero (todos los núcleos): ¿estaba la máquina ocupada o parada?
  static uint64_t last_sys_idle = 0, last_sys_busy = 0;
  uint64_t sys_idle = 0, sys_busy = 0;
  {
    FILETIME fi, fk, fu;
    if (GetSystemTimes(&fi, &fk, &fu)) {
      auto n = [](const FILETIME& f) { return (uint64_t(f.dwHighDateTime) << 32 | f.dwLowDateTime) / 10; };
      sys_idle = n(fi);
      sys_busy = n(fk) + n(fu) - n(fi);  // el tiempo de núcleo incluye el ocioso
    }
  }
  // Lecturas de página del sistema (fallos de página que van a disco), de SYSTEM_PERFORMANCE_INFORMATION.
  static uint32_t last_page_reads = 0, last_page_read_ios = 0;
  uint32_t page_reads = 0, page_read_ios = 0;
  {
    using QueryFn = LONG(WINAPI*)(int, void*, ULONG, ULONG*);
    static const auto query = reinterpret_cast<QueryFn>(
        reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQuerySystemInformation")));
    alignas(8) uint8_t perf[512] = {};
    ULONG got = 0;
    if (query && query(2, perf, sizeof(perf), &got) >= 0 && got >= 88) {
      std::memcpy(&page_reads, perf + 80, 4);
      std::memcpy(&page_read_ios, perf + 84, 4);
    }
  }
  using Clock = std::chrono::steady_clock;
  static Clock::time_point last;
  static uint64_t last_cpu = 0, last_proc = 0;
  static IO_COUNTERS last_io{};
  IO_COUNTERS io{};
  GetProcessIoCounters(GetCurrentProcess(), &io);
  auto cpu_of = [](bool process) -> uint64_t {
    FILETIME a, b, k, u;
    if (!(process ? GetProcessTimes(GetCurrentProcess(), &a, &b, &k, &u)
                  : GetThreadTimes(GetCurrentThread(), &a, &b, &k, &u))) return 0;
    auto n = [](const FILETIME& f) { return (uint64_t(f.dwHighDateTime) << 32 | f.dwLowDateTime) / 10; };
    return n(k) + n(u);
  };
  const auto now = Clock::now();
  const uint64_t cpu = cpu_of(false), proc = cpu_of(true);
  const int64_t us = std::chrono::duration_cast<std::chrono::microseconds>(now - last).count();
  const int64_t waited = g_wait_recorded_us.exchange(0), gpu_waited = g_gpu_wait_us.exchange(0);
  // Medida fina (los tiempos de GetThreadTimes van a saltos de 15,6 ms): ciclos del hilo y fallos de página.
  static uint64_t last_cycles = 0, last_faults = 0;
  static double cycles_per_us = 0;
  ULONG64 cycles = 0;
  QueryThreadCycleTime(GetCurrentThread(), &cycles);
  PROCESS_MEMORY_COUNTERS pmc{};
  pmc.cb = sizeof(pmc);
  K32GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc));
  {  // frecuencia del contador de ciclos entre dos llamadas (sin dormir el hilo de render)
    static uint64_t first_tsc = 0;
    static int64_t first_qpc = 0;
    LARGE_INTEGER f, now_qpc;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&now_qpc);
    const uint64_t tsc = __rdtsc();
    if (!first_tsc) {
      first_tsc = tsc, first_qpc = now_qpc.QuadPart;
    } else if (now_qpc.QuadPart > first_qpc) {
      cycles_per_us = double(tsc - first_tsc) / (double(now_qpc.QuadPart - first_qpc) * 1e6 / double(f.QuadPart));
    }
  }
  if (cycles_per_us <= 0) cycles_per_us = 3000.0;  // primera llamada: valor aproximado (solo afecta al informe)
  if (last != Clock::time_point{} && us > 50000 && us < 2000000)
    REXLOG_WARN("AC6 VK cuadro lento: {:.1f} ms entre Swaps; el hilo de render del juego usó {:.1f} ms de CPU ({:.1f} ms "
                "medidos por ciclos) y esperó "
                "{:.1f} ms a la grabación; la grabación esperó {:.1f} ms a la GPU; proceso {:.1f} ms de CPU; {} fallos de página; "
                "{} órdenes en cola; disco: {} lecturas ({} KB), {} escrituras ({} KB), {} otras; el juego esperó {} veces, "
                "{:.1f} ms en total (la mayor {:.1f} ms: {} {:08X} desde {:08X}); durmió {:.1f} ms esperando a la GPU emulada ({} veces); sistema: {:.0f} ms de CPU ocupada y {:.0f} ms ociosa; páginas leídas de disco en todo el sistema: {} en {} lecturas", us / 1000.0,
                (cpu - last_cpu) / 1000.0, (cycles - last_cycles) / cycles_per_us / 1000.0, waited / 1000.0,
                gpu_waited / 1000.0, (proc - last_proc) / 1000.0, pmc.PageFaultCount - last_faults,
                g_pushed.load() - g_processed.load(), io.ReadOperationCount - last_io.ReadOperationCount,
                (io.ReadTransferCount - last_io.ReadTransferCount) >> 10, io.WriteOperationCount - last_io.WriteOperationCount,
                (io.WriteTransferCount - last_io.WriteTransferCount) >> 10, io.OtherOperationCount - last_io.OtherOperationCount,
                wait_n, wait_total, wait_max, wait_what, wait_obj, wait_lr, gpu_sleep_us / 1000.0, gpu_sleep_n, (sys_busy - last_sys_busy) / 1000.0,
                (sys_idle - last_sys_idle) / 1000.0, page_reads - last_page_reads, page_read_ios - last_page_read_ios);
  last_page_reads = page_reads;
  last_page_read_ios = page_read_ios;
  last_sys_idle = sys_idle;
  last_sys_busy = sys_busy;
  last_cycles = cycles;
  last_faults = pmc.PageFaultCount;
  last_io = io;
  last = now;
  last_cpu = cpu;
  last_proc = proc;
}

void OnSwap(uint32_t device, uint32_t front_buffer, const uint8_t* base) {
  if (!Active() || !device) return;
  ReportSlowSwap();
  g_swap_seen.store(true, std::memory_order_relaxed);
  Cmd c{CmdType::kSwap};
  c.movie = ac6::ConsumeDiscMovieDraw();
  c.flags = c.movie != 0;
  ReadBound(device, base, c);
  c.a = front_buffer;
  ReadFetch(base, front_buffer, c);
  Push(c);
  g_have_last_bind = false;
  CaptureOnFrame();
}

void OnBeginTiling(uint32_t device, uint32_t flags, uint32_t count, uint32_t rects,
                   uint32_t clear_color, float z, uint32_t stencil, const uint8_t* base) {
  if (!Active() || !device) return;
  Cmd c{CmdType::kTilingBegin};
  c.stencil = stencil;
  ReadBound(device, base, c);
  c.flags = flags;
  c.rect_count = rects ? std::min(count, kMaxClearRects) : 0;
  for (uint32_t i = 0; i < c.rect_count; ++i)
    for (uint32_t j = 0; j < 4; ++j) c.rects[i][j] = int32_t(U32(base, rects + 16 * i + 4 * j));
  c.a = count;
  c.b = clear_color;
  c.z = z;
  ReadVector4(base, clear_color, c);
  Push(c);
  g_have_last_bind = false;
}

void OnEndTiling(uint32_t device, uint32_t flags, uint32_t rects, uint32_t dest_texture,
                 uint32_t clear_color, float z, const uint8_t* base) {
  if (!Active() || !device) return;
  Cmd c{CmdType::kTilingEnd};
  ReadBound(device, base, c);
  c.flags = flags;
  c.a = rects;
  c.b = dest_texture;
  c.c = clear_color;
  c.z = z;
  Push(c);
  g_have_last_bind = false;
}

void OnGpuWait(uint32_t device) {
  if (!Active() || !device) return;
  Cmd c{CmdType::kGpuWait};
  c.a = device;
  Push(c);
}

void OnGamma(uint32_t device, bool pwl, uint32_t ramp) {
  if (!Active() || !device) return;
  Cmd c{CmdType::kGamma};
  c.flags = pwl;
  c.a = ramp;
  Push(c);
}

void OnShaderCreate(bool pixel, uint32_t object, uint32_t function, const uint8_t* base) {
  if (!Active()) return;
  Cmd c{CmdType::kShader};
  c.flags = pixel;
  c.a = object;
  c.b = function;
  const uint64_t hash = shaders::Submit(pixel, object, base);
  c.c = uint32_t(hash);  // parte baja del hash del contenedor (0 = no válido)
  Push(c);
}

void OnInlineQuads(uint32_t device, uint32_t vertex_count, uint32_t vertices) {
  if (!Active() || !device) return;
  Cmd c{CmdType::kInlineQuads};
  c.a = vertices;
  c.b = vertex_count;
  c.c = 20;  // bytes por vértice (0x821DEED0 llama a 0x821DEA48 con zancada 20)
  Push(c);
}

bool Presenting() { return g_presenting && Active(); }
bool ReplacesGpu() { return g_replaces && Active(); }

void WaitRecorded() {
  if (!ReplacesGpu()) return;
  const uint64_t target = g_pushed.load();
  if (g_processed.load() >= target) return;
  g_queue_cv.notify_one();
  const auto t0 = std::chrono::steady_clock::now();
  std::unique_lock lock(g_done_mutex);
  g_done_cv.wait_for(lock, std::chrono::milliseconds(500),
                     [&] { return g_processed.load() >= target || !Active(); });
  g_wait_recorded_us += std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0).count();
}

void SessionAverages(double& gpu_ms, double& cpu_ms) {
  const uint64_t n = g_session_gpu_samples.load(std::memory_order_relaxed);
  gpu_ms = n ? g_session_gpu_us.load(std::memory_order_relaxed) / 1000.0 / double(n) : 0.0;
  cpu_ms = n ? g_session_busy_us.load(std::memory_order_relaxed) / 1000.0 / double(n) : 0.0;
}

void SessionCounters(uint64_t& gpu_us, uint64_t& gpu_samples, uint64_t& busy_us) {
  gpu_us = g_session_gpu_us.load(std::memory_order_relaxed);
  gpu_samples = g_session_gpu_samples.load(std::memory_order_relaxed);
  busy_us = g_session_busy_us.load(std::memory_order_relaxed);
}

void SavePipelineCacheNow() {
  if (g_r) SavePipelineCache(g_r->device.get(), false);
}

}  // namespace ac6::vk
