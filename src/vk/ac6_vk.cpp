// AC6 Vulkan: renderer propio sobre plume (ver ac6_vk.h y documentos/PLAN-VULKAN.md).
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

#include <functional>
#include "ac6_vk.h"
#include "ac6_vk_debug.h"
#include "ac6_vk_dlss_xess.h"
#include "ac6_vk_present.h"
#include <native/ui/ac6_vk_compose.h>
#include "ac6_vk_remaster.h"
#include "ac6_vk_shaders.h"

#include "../ac6_autotest.h"
#include "../ac6_native_state.h"
#include "../render_hooks.h"
#include <memory>
#include <unordered_set>
namespace rex::graphics::ac6fsr {  // ac6_fsr.h trae windows.h
bool Active();
bool NextExternalJitter(float& x_pixels, float& y_pixels);
bool PrehudEnabled();
std::shared_ptr<const std::unordered_set<uint64_t>> DynamicKeys();
}  // namespace rex::graphics::ac6fsr
#include "../ac6_backend_fixes/ac6_widescreen.h"

#include <rex/cvar.h>
#include <rex/graphics/graphics_system.h>
#include <rex/logging.h>
#include <rex/logging/api.h>
#include <rex/memory/utils.h>
#include <rex/system/xmemory.h>
#include <rex/graphics/pipeline/texture/info.h>
#include <rex/graphics/pipeline/texture/util.h>
#include <rex/graphics/xenos.h>

#include <plume_render_interface.h>

#include <fmt/format.h>
#include <xxhash.h>

#include <algorithm>
#include <execution>
#include <array>
#include <unordered_set>
#include <bit>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <set>
#include <unordered_map>
#include <optional>
#include <memory>
#include <mutex>
#include <thread>
#include <tuple>
#include <vector>

REXCVAR_DECLARE(bool, ac6_terrain_hd);
REXCVAR_DECLARE(bool, ac6_widescreen);
REXCVAR_DECLARE(bool, ac6_flare_drop_quad2);
REXCVAR_DECLARE(std::string, ac6_screenshot_dir);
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
                      "Renderer Vulkan propio: todo (por defecto) | off (motor D3D12) | presenta | sombra (V1: superficies y borrados reales en "
                      "una cola aparte, sin presentar)");
REXCVAR_DEFINE_BOOL(ac6_sin_d3d12, true, "AC6/Vulkan",
                    "E5: con el renderer propio (todo), sin D3D12: procesador de órdenes, presentador y ventana en "
                    "Vulkan, sin crear el dispositivo D3D12. false: el motor D3D12 del SDK sigue debajo (como antes)")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);
REXCVAR_DEFINE_DOUBLE(ac6_vk_scale, 0.0, "AC6/Vulkan",
                      "Escala de las superficies del renderer propio (1.5 = 1080p nativo; 0 = la de los ajustes)");
REXCVAR_DEFINE_STRING(ac6_upscale_quality, "manual", "AC6/Vulkan",
                      "Resolución interna según la pantalla con FSR: manual | native | quality (1.5) | "
                      "balanced (1.7) | performance (2) | ultra (3)");
REXCVAR_DECLARE(int32_t, draw_resolution_scale_x);
REXCVAR_DECLARE(int32_t, window_height);
REXCVAR_DECLARE(bool, ac6_precache_only);
REXCVAR_DEFINE_BOOL(ac6_vk_pipelines_only, false, "AC6/Vulkan",
                    "Compilador: crea todos los pipelines del pack (sin arrancar el juego), los deja en la caché "
                    "del controlador y cierra");
REXCVAR_DECLARE(bool, fullscreen);
REXCVAR_DECLARE(std::string, present_effect);
REXCVAR_DECLARE(std::string, ac6_fsr3_output);
REXCVAR_DECLARE(int32_t, anisotropic_override);
REXCVAR_DEFINE_BOOL(ac6_vk_gamma, true, "AC6/Vulkan",
                    "E1.1: el renderer propio aplica la rampa de gamma del juego (D3D12 aplica entonces la "
                    "identidad). Sin efecto con FSR 3.1, DLSS, XeSS o NIS, que componen antes de la gamma");
REXCVAR_DEFINE_BOOL(ac6_vk_pass_times, false, "AC6/Vulkan",
                    "Diagnóstico: tiempo de GPU por pase y resolves que nadie lee, en el registro");
REXCVAR_DEFINE_STRING(ac6_vk_capture, "", "AC6/Vulkan",
                      "Archivo de captura del renderer propio (vacío = sin captura; requiere modo sombra)");
REXCVAR_DEFINE_DOUBLE(ac6_vk_capture_start, 60.0, "AC6/Vulkan",
                      "Segundos desde el arranque del renderer propio hasta que empieza la captura");
REXCVAR_DEFINE_BOOL(ac6_vk_capture_flight, false, "AC6/Vulkan", "La captura espera a estar en vuelo");
REXCVAR_DEFINE_STRING(ac6_vk_skip_ps, "", "AC6/Vulkan", "Depuración: no dibuja con este objeto de shader (hexadecimal)");
REXCVAR_DEFINE_STRING(ac6_vk_replay_dump, "", "AC6/Vulkan",
                      "Carpeta donde la reproducción vuelca los pasos del último cuadro (BMP)");
REXCVAR_DEFINE_INT32(ac6_vk_capture_frames, 3, "AC6/Vulkan", "Cuadros que graba la captura");
REXCVAR_DEFINE_BOOL(ac6_vk_capture_memory, true, "AC6/Vulkan",
                    "La captura incluye la memoria física del invitado (512 MB)");
REXCVAR_DEFINE_STRING(ac6_vk_replay, "", "AC6/Vulkan",
                      "Reproduce esta captura sin arrancar el juego, escribe <captura>.informe.txt y sale");
REXCVAR_DEFINE_INT32(ac6_vk_replay_loops, 1, "AC6/Vulkan",
                     "Veces que se reproduce la captura (para medir tiempos)");

namespace plume {
std::unique_ptr<RenderInterface> CreateVulkanInterface();
bool ac6HasResizableBar(RenderDevice* device);
void ac6LoadPipelineCache(RenderDevice* device, const void* data, size_t size);
std::vector<uint8_t> ac6SavePipelineCache(RenderDevice* device, bool destroy);
}

namespace rex::graphics {
extern void (*ac6_wait_recorded)();  // command_processor.cpp
extern bool (*ac6_replaces_gpu)();
}

namespace ac6::vk {
namespace {

constexpr uint32_t kPassQueries = 256;
constexpr uint32_t kEdramTiles = 2048;  // bloques de 80x16 muestras de 32 bits
constexpr uint32_t kFrameSlots = 3;
constexpr uint32_t kMaxImages = 512;
constexpr size_t kMaxQueue = 200000;
constexpr uint32_t kMaxClearRects = 8;

// ---------------------------------------------------------------------------------------------
// Registros de la cola

struct SurfKey {
  uint32_t base = 0, pitch = 0, height = 0, samples = 0, format = 0;
  bool depth = false;
  auto Tie() const { return std::tie(base, pitch, height, samples, format, depth); }
  bool operator<(const SurfKey& o) const { return Tie() < o.Tie(); }
  bool operator==(const SurfKey& o) const { return Tie() == o.Tie(); }
};
struct SurfKeyHash {
  size_t operator()(const SurfKey& k) const {
    const uint64_t a = uint64_t(k.base) | uint64_t(k.pitch) << 16 | uint64_t(k.height) << 32 | uint64_t(k.samples) << 48;
    const uint64_t h = (a ^ ((uint64_t(k.format) << 1 | k.depth) * 0x9E3779B97F4A7C15ull)) * 0xC2B2AE3D27D4EB4Full;
    return size_t(h ^ (h >> 29));
  }
};

// kFrame: frontera de cuadro del SDK (salta ~2 veces por cuadro; solo cuenta si el juego aún no
// ha llamado a Swap). kSwap: D3DDevice_Swap, el cuadro real (paso 7).
enum class CmdType : uint8_t {
  kBind, kClear, kResolve, kFrame,
  kSwap, kTilingBegin, kTilingEnd, kGpuWait, kGamma, kShader, kInlineQuads,
  kDraw  // paso 9: un draw con su instantánea de estado (payload)
};

constexpr uint32_t kNoPayload = 0xFFFFFFFFu;

// Paso 9: instantánea de estado de un draw en el payload (palabras). Las 4 primeras van en el
// orden del anfitrión; el resto, registros tal cual están en el dispositivo (big-endian).
enum StateWord : uint32_t {
  kStateVertexShader,  // objeto VS del dispositivo (+0x3190)
  kStatePixelShader,   // objeto PS (+0x318C)
  kStateIndexBuffer,   // objeto de índices (+0x308C)
  kStateIndexAddress,  // dirección física de los índices (0 sin índices)
  kStateIndex32,       // 1: índices de 32 bits
  kStateVsCodeWords,   // palabras del microcódigo parcheado del VS que van tras el estado (0: el del objeto)
  kStateInlineWords,   // vértices en línea (0x821DEED0) que van detrás, big-endian
  kStateHeaderWords
};
constexpr uint32_t kStateRegs = kStateHeaderWords;  // registros de contexto (kRegBlocks)
constexpr uint32_t kStateFetch = kStateRegs + native::kBlockRegisterCount;  // 0x4800-0x48BF
// Paso 11: constantes bool (8 palabras) y loop (32) del dispositivo, en +0x2780 (sonda del
// 23/11/2026: el registro 0x4927 está en +0x281C en el 100 % de los draws).
constexpr uint32_t kDevBoolLoop = 0x2780, kBoolLoopWords = 40;
constexpr uint32_t kStateBoolLoop = kStateFetch + native::kFetchConstants.count;
constexpr uint32_t kStateWords = kStateBoolLoop + kBoolLoopWords;
constexpr uint32_t kConstWords = native::kAluConstants.count;  // 0x4000-0x47FF, big-endian
// Las constantes viajan por bloques de 64 bytes: 4 palabras de máscara (128 bloques) y luego solo los
// bloques que cambiaron desde el draw anterior, en ese orden. Casi todos los draws cambian unas pocas
// matrices: así no se copian ni se intercambian los 8 KB enteros por draw (1600 veces por cuadro).
constexpr uint32_t kConstBlockWords = 16, kConstBlocks = kConstWords / kConstBlockWords, kConstMaskWords = kConstBlocks / 32;

struct Cmd {
  CmdType type;
  uint8_t mask = 0;  // bit r: RT r enlazado (0-3); bit 4: profundidad enlazada
  SurfKey keys[5];
  uint32_t flags = 0, color = 0, stencil = 0, rect_count = 0;
  float z = 0.0f;
  int32_t rects[kMaxClearRects][4] = {};  // D3DRECT del juego: x1, y1, x2, y2
  // Argumentos crudos de los ganchos del paso 7 (ver On* en ac6_vk.h).
  uint32_t a = 0, b = 0, c = 0;
  // Paso 8: color de borrado en coma flotante (D3DVECTOR4 de Resolve y BeginTiling: x=R, y=G,
  // z=B, w=A); si float_color es 0 se usa el D3DCOLOR empaquetado de `color`.
  float fcolor[4] = {};
  // Constante de fetch de la textura de destino (Resolve) o del front buffer (Swap), leída en el
  // gancho: el objeto puede cambiar (o no estar, en la reproducción) cuando se graba.
  uint32_t fetch[6] = {};
  int32_t dest_x = 0, dest_y = 0;      // Resolve: punto de destino
  uint32_t dest_level = 0, dest_slice = 0;
  uint32_t float_color = 0;
  int32_t base_vertex = 0;  // kDraw con índices: se suma a cada índice (VGT_INDX_OFFSET)
  // Paso 9 (kDraw): posición de la instantánea en el payload del lote y de las constantes ALU
  // si cambiaron desde el draw anterior (kNoPayload si no).
  uint32_t payload = kNoPayload, const_payload = kNoPayload;
};

static_assert(std::is_trivially_copyable_v<Cmd>);

// Formato de captura (.ac6vk): cabecera, memoria física (si la hay) y los Cmd tal cual.
struct CaptureHeader {
  char magic[8] = {'A', 'C', '6', 'V', 'K', 'C', 'A', 'P'};
  uint32_t version = 11;  // 2: tipos del paso 7; 3: colores de borrado (paso 8); 4: estado (paso 9);
                         // 5: bool y loop en la instantánea (paso 11); 11: constantes por bloques cambiados
  uint32_t cmd_size = sizeof(Cmd);
  uint32_t frames = 0;
  uint32_t has_memory = 0;
  uint64_t memory_size = 0;
  uint64_t cmd_count = 0;
  double scale = 1.0;  // ac6_vk_scale al capturar (informativo)
  uint64_t payload_words = 0;  // paso 9: palabras del payload, tras los Cmd
};
constexpr uint64_t kPhysicalMemorySize = 512ull * 1024 * 1024;

std::string Describe(const SurfKey& k) {
  return fmt::format("{} b{} p{} h{} {}x f{}", k.depth ? "Z" : "C", k.base, k.pitch, k.height,
                     1u << k.samples, k.format);
}

uint32_t Swap32(uint32_t v) { return _byteswap_ulong(v); }

uint32_t U32(const uint8_t* base, uint32_t a) {
  return rex::memory::load_and_swap<uint32_t>(base + a);
}

// Memoria del juego desde el hilo de grabación: las direcciones físicas (0xA0000000 en adelante)
// se leen por la vista física, que también existe en la reproducción.
rex::memory::Memory* g_memory = nullptr;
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

// ---------------------------------------------------------------------------------------------
// Estado compartido con el hilo del juego

std::mutex g_queue_mutex;
std::condition_variable g_queue_cv;
bool g_presenting = false, g_replaces = false;
std::atomic<uint64_t> g_pushed{0}, g_processed{0};
std::condition_variable g_done_cv;
std::mutex g_done_mutex;
std::vector<Cmd> g_queue;
std::vector<uint32_t> g_payload;  // paso 9: instantáneas de los Cmd de g_queue (mismo lote)
bool g_stop = false;
std::atomic<bool> g_active{false};
std::atomic<uint64_t> g_draws{0}, g_dropped{0};
std::atomic<uint64_t> g_pm4_consts{0}, g_pm4_misses{0};
std::array<std::atomic<uint32_t>, 128> g_pm4_ops{};  // depuración: paquetes tipo 3 por código
std::array<std::atomic<uint32_t>, 8> g_pm4_ctypes{};  // SET_CONSTANT por tipo
std::atomic<uint32_t> g_pm4_t0{0}, g_pm4_t0_alu{0}, g_pm4_bad{0};
bool g_frame_debug_dump = false;  // constantes leídas del búfer PM4
// Último enlace encolado (para no encolar uno por draw).
Cmd g_last_bind{CmdType::kBind};
bool g_have_last_bind = false;
std::atomic<bool> g_swap_seen{false};
std::atomic<bool> g_force_consts{false};  // paso 9: el próximo draw manda las constantes enteras  // el juego ya llama a Swap: el cuadro lo marca Swap

// Captura (hilo del juego y de la frontera de cuadro; protegida por g_queue_mutex).
struct CaptureState {
  std::string path;
  uint64_t frame = 0;
  uint32_t frames = 0, wanted = 0;
  bool on = false, done = false;
  std::chrono::steady_clock::time_point start_time;
  std::vector<Cmd> cmds;
  std::vector<uint32_t> payload;
  std::vector<uint8_t> memory;
  // Memoria que cambió en cada cuadro capturado (los vértices dinámicos se escriben sobre la
  // marcha): [orden donde empieza el cuadro][páginas][página, 4096 B]..., tras el payload.
  std::vector<uint8_t> shadow, patches;
  uint32_t frame_first_cmd = 0;
};
CaptureState g_cap;
std::thread g_cap_writer;

// Añade un trozo al payload y devuelve su posición.
uint32_t AppendPayload(std::vector<uint32_t>& v, const uint32_t* data, uint32_t words) {
  const uint32_t at = uint32_t(v.size());
  v.insert(v.end(), data, data + words);
  return at;
}

// Encola una orden; `state` y `consts` (paso 9) son su instantánea y sus constantes ALU, que van
// al payload del lote (y al de la captura, con las posiciones de la captura).
void Push(const Cmd& c, const uint32_t* state = nullptr, uint32_t state_words = 0,
          const uint32_t* consts = nullptr, uint32_t const_words = 0) {
  uint64_t pushed;
  {
    std::lock_guard lock(g_queue_mutex);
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

// ---------------------------------------------------------------------------------------------
// Lado plume (solo el hilo de grabación, salvo Initialize y Shutdown)

struct Image {
  SurfKey key;
  uint32_t index = 0;
  std::unique_ptr<plume::RenderTexture> texture;
  std::unique_ptr<plume::RenderFramebuffer> framebuffer;  // solo esta superficie (borrados)
  plume::RenderTextureLayout layout = plume::RenderTextureLayout::UNKNOWN;
  plume::RenderFormat format = plume::RenderFormat::UNKNOWN;
  uint32_t width = 0, height = 0;
  uint32_t tiles = 0;          // bloques de EDRAM que ocupa
  bool pending_clear = false;  // borrada y aún sin dibujar
  bool owns_all = false;       // es dueña de todos sus bloques de EDRAM (ModelWrite no hace nada)
  // Último borrado completo (para repetirlo en otra superficie que comparta la EDRAM con distinto
  // formato, pitch o MSAA, donde no se puede copiar).
  Cmd last_clear{CmdType::kClear};
  bool clear_depth = false, clear_stencil = false;
  // Resolve de profundidad: vista de la profundidad para leerla en un shader (se crea al usarla).
  std::unique_ptr<plume::RenderTextureView> sampled_view;
};

struct FrameSlot {
  std::unique_ptr<plume::RenderCommandList> list;
  std::unique_ptr<plume::RenderCommandFence> fence;
  std::unique_ptr<plume::RenderQueryPool> queries;
  std::vector<std::string> pass_names;  // ac6_vk_pass_times: pase que empieza en cada marca
  bool submitted = false;
  // Paso 11: anillo de constantes del cuadro (búfer de subida con dirección de dispositivo; los
  // shaders lo leen con vk::RawBufferLoad desde las constantes push).
  std::unique_ptr<plume::RenderBuffer> consts;
  uint8_t* consts_map = nullptr;
  uint64_t consts_addr = 0;
  uint32_t consts_used = 0;
  // Paso 12: anillo de índices del cuadro (con los bytes ya intercambiados).
  std::unique_ptr<plume::RenderBuffer> indices;
  uint8_t* indices_map = nullptr;
  uint32_t indices_used = 0;
  // Anillo de vértices dinámicos del cuadro (ya intercambiados).
  std::unique_ptr<plume::RenderBuffer> vertices;
  uint8_t* vertices_map = nullptr;
  uint32_t vertices_used = 0;
  // Depuración: luminancias 1x1 resueltas en el cuadro (ac6_vk_exposure_log).
  std::unique_ptr<plume::RenderBuffer> lum;
  std::vector<uint32_t> lum_base;
};

// Paso 11: bloques por draw. VS c0-c255 (4096 B), PS c0-c223 (3584 B; XenosRecomp no pasa de
// 224) y compartidas (1024 B: índices de textura y sampler por ranura, y desde +512 g_Booleans,
// g_SwappedTexcoords, g_HalfPixelOffset y g_AlphaThreshold; ver shader_common.h).
constexpr uint32_t kConstRing = 16u << 20, kConstAlign = 256;
constexpr uint32_t kVsConstBytes = 256 * 16, kPsConstBytes = 224 * 16, kSharedBytes = 1344;
struct DrawConstants {
  uint64_t vs = 0, ps = 0, shared = 0;  // direcciones de dispositivo (las constantes push)
};

// Paso 12: búfer de vértices del juego ya con los bytes en el orden del PC. Se guarda entre
// cuadros por (dirección, tamaño) y se comprueba su contenido con XXH3 una vez por cuadro.
struct VertexBuffer {
  std::unique_ptr<plume::RenderBuffer> buffer;
  uint64_t hash = 0, checked_frame = ~0ull, used_frame = 0, sample = 0, changed_frame = 0;
  bool recheck = false;  // el hilo comprobador vio un cambio
  uint32_t size = 0;
  // Contenido que difiere del búfer persistente: copia en el anillo del cuadro (sin crear búferes
  // de Vulkan por cada cambio).
  uint64_t ring_hash = 0, ring_frame = ~0ull;
  uint32_t ring_offset = 0;
  bool in_ring = false;  // el último uso fue el anillo
  // La clave es la dirección final: el juego enlaza el mismo búfer empezando en el primer
  // vértice de cada draw (base que avanza). `base` es la dirección más baja vista.
  uint32_t base = 0;
  uint32_t last_start = 0;
  uint64_t start_frame = ~0ull;
  uint32_t starts_in_frame = 0;
  uint64_t dyn_hash = 0, dyn_frame = ~0ull;  // contenido cambiado, copiado al anillo
  uint32_t dyn_offset = 0;
  uint32_t last_from = 0, last_to = 0;
  uint64_t last_draw = ~0ull;
  bool many_starts = false;
  bool streaming = false;  // varios comienzos en un cuadro: se copia solo lo que usa cada draw
};
// Búferes viejos que aún puede leer la GPU: se sueltan cuando su cuadro ha salido.
struct RetiredBuffer {
  std::unique_ptr<plume::RenderBuffer> buffer;
  uint64_t frame;
};
// Subida de texturas: trozos persistentes ya mapeados que se reutilizan cuando la GPU acaba con ellos.
struct StagingChunk {
  std::unique_ptr<plume::RenderBuffer> buffer;
  uint8_t* map = nullptr;
  uint64_t size = 0, used = 0, frame = 0;
};
// Descripción de vértices del draw actual (la usará el paso 14).
struct VertexBinding {
  plume::RenderBuffer* buffer;
  uint32_t stride;  // bytes
  uint64_t offset = 0;
  uint32_t size = 0;
  int64_t shift = 0;
  uint32_t guest = 0, endian = 0;  // dirección física (del primer vértice enlazado) y endianness
};
// Trozo de vértices listo para enlazar.
struct VertexSlice {
  plume::RenderBuffer* buffer = nullptr;
  uint64_t offset = 0;
  uint32_t size = 0;
  int64_t shift = 0;  // bytes que hay que restar a la dirección (trozo que no empieza en el vértice 0)
};
struct VertexAttribute {
  uint32_t location, binding, offset;  // offset en bytes
  plume::RenderFormat format;
  uint32_t usage = 0xFF;  // uso de D3D (0: posición)
  uint32_t guest_format = 0;  // formato de vértice de Xenos
};
constexpr uint32_t kIndexRing = 32u << 20;
constexpr uint32_t kVertexRing = 64u << 20;     // vértices dinámicos por cuadro
constexpr uint32_t kVertexRingMax = 8u << 20;   // más grandes: búfer persistente nuevo

// Paso 13: texturas del juego. Índices en 4 conjuntos de descriptores sin límite (2D, 3D, cubo y
// samplers, como espera shader_common.h); el 0 de cada uno es una textura negra de 1x1.
constexpr uint32_t kTextureDescriptors = 8192, kSamplerDescriptors = 1024, kTexDims = 3;
struct GuestTexture {
  std::unique_ptr<plume::RenderTexture> texture;
  std::unique_ptr<plume::RenderTextureView> view;
  uint32_t descriptor = 0, dim = 0;  // dim: 0 2D, 1 3D, 2 cubo
  uint64_t hash = 0, checked_frame = ~0ull, used_frame = 0;
  uint64_t sample = 0, changed_frame = 0;
  bool recheck = false;  // muestra rápida y último cuadro con cambios
  uint32_t base_address = 0, base_bytes = 0;
};
struct RetiredTexture {
  std::unique_ptr<plume::RenderTexture> texture;
  std::unique_ptr<plume::RenderTextureView> view;
  uint32_t descriptor, dim;
  uint64_t frame;
};

std::atomic<int64_t> g_gpu_wait_us{0};  // lo que esperó la grabación a la GPU (para los cuadros lentos)
std::atomic<uint64_t> g_session_gpu_us{0}, g_session_gpu_samples{0}, g_session_busy_us{0};

// Comprobación entera de lo estable en otro hilo (leer 20 MB por cuadro era lo más caro del draw): si
// algo cambió, el cuadro siguiente lo mira entero en el acto.
class Checker {
 public:
  struct Job {
    uint64_t key;
    const uint8_t *a, *b;  // b: mips (puede no haber)
    uint32_t a_bytes, b_bytes;
    uint64_t hash;
    bool vertices;
  };
  void Push(const Job& j) {
    if (jobs_.size() < 4096) jobs_.push_back(j);
  }
  // Al acabar el cuadro: entrega los trabajos y recoge lo que cambió.
  template <class F>
  void Frame(F&& changed) {
    std::vector<Job> done;
    {
      std::lock_guard lock(mutex_);
      done.swap(changed_);
      if (queue_.size() < 4096) queue_.insert(queue_.end(), jobs_.begin(), jobs_.end());
    }
    jobs_.clear();
    if (!thread_.joinable()) thread_ = std::jthread([this](std::stop_token st) { Run(st); });
    ready_.notify_one();
    for (const Job& j : done) changed(j);
  }
  static uint64_t Hash(const uint8_t* a, uint32_t an, const uint8_t* b, uint32_t bn) {
    uint64_t h = an ? XXH3_64bits(a, an) : 0;
    if (bn) h = XXH3_64bits_withSeed(b, bn, h);
    return h;
  }

 private:
  void Run(std::stop_token st) {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    std::vector<Job> work;
    while (!st.stop_requested()) {
      {
        std::unique_lock lock(mutex_);
        ready_.wait(lock, st, [&] { return !queue_.empty(); });
        work.swap(queue_);
      }
      for (const Job& j : work) {
        if (st.stop_requested()) return;
        if (Hash(j.a, j.a_bytes, j.b, j.b_bytes) == j.hash) continue;
        std::lock_guard lock(mutex_);
        changed_.push_back(j);
      }
      work.clear();
    }
  }
  std::vector<Job> jobs_, queue_, changed_;
  std::mutex mutex_;
  std::condition_variable_any ready_;
  std::jthread thread_;
};

struct Renderer {
  std::unique_ptr<plume::RenderInterface> iface;
  std::unique_ptr<plume::RenderDevice> device;
  bool gpu_upload = false;  // Resizable BAR: vértices persistentes en la memoria de la tarjeta
  std::unique_ptr<plume::RenderCommandQueue> queue;
  plume::RenderFormat d24s8 = plume::RenderFormat::D24_UNORM_S8_UINT;
  std::array<FrameSlot, kFrameSlots> slots;
  uint32_t slot = 0;
  bool recording = false;

  std::unordered_map<SurfKey, uint32_t, SurfKeyHash> index;
  std::set<std::array<uint32_t, 4>> jitter_seen;
  std::vector<std::unique_ptr<Image>> images;
  std::array<uint32_t, kEdramTiles> owner;
  uint64_t image_bytes = 0;
  bool image_limit_logged = false;

  // Contadores de la ventana de 5 s.
  uint64_t frames = 0, binds = 0, copies = 0, copies_saved = 0, color_clears = 0,
           depth_clears = 0, rect_clears = 0, resolves = 0, resolve_clears = 0;
  std::map<std::string, std::pair<double, uint64_t>> pass_times;
  std::map<std::string, uint64_t> unread;
  uint64_t pass_frames = 0;  // resolves sobrescritos sin que nadie los leyera
  double gpu_ms_sum = 0, gpu_ms_max = 0;
  uint64_t gpu_samples = 0;
  bool report = true;  // informe cada 5 s (no en la reproducción)
  uint64_t frame_number = 0;  // cuadros enviados desde el inicio
  bool swap_seen = false;     // el juego llama a Swap: kFrame deja de cerrar cuadros
  // Paso 7: contadores de la ventana de 5 s.
  uint64_t swaps = 0, tiling_begins = 0, tiling_ends = 0, tiles = 0, gpu_waits = 0, gammas = 0,
           vs_created = 0, ps_created = 0, inline_quads = 0, inline_vertices = 0;
  debug::Breadcrumbs crumbs;  // paso 6: marcas de GPU
  // Paso 9: estado del draw actual (del payload) y constantes ALU vigentes, ya en el orden del
  // anfitrión; contadores para el informe.
  std::array<uint32_t, kStateWords> state{};
  std::vector<uint32_t> inline_data;
  std::vector<uint32_t> vs_code;  // microcódigo del anillo del draw (big-endian), vacío si no hay
  std::array<uint32_t, kConstWords> consts{};
  std::array<uint32_t, kConstWords> consts_game{};  // las del juego, sin los arreglos de ApplyGameFixes
  bool consts_patched = false;                       // consts difiere de consts_game por un arreglo
  bool have_consts = false;
  uint64_t state_draws = 0, const_uploads = 0, draws_without_consts = 0, draws_no_shader = 0;
  uint64_t indexed_draws = 0, draw_primitives = 0;
  std::unordered_set<uint64_t> shader_pairs;
  // Paso 11: direcciones vigentes de las constantes y si hay que subirlas de nuevo.
  DrawConstants draw_consts;
  std::array<uint32_t, kVsConstBytes / 4> last_vs{};  // copia de lo último subido
  std::array<uint32_t, kPsConstBytes / 4> last_ps{};
  bool alu_dirty = true, shared_dirty = true;
  std::array<uint32_t, kBoolLoopWords> bool_loop{};
  uint64_t const_bytes = 0, shared_uploads = 0, ring_overflows = 0;
  // Paso 12: vértices e índices.
  std::unordered_map<uint64_t, VertexBuffer> vertex_buffers;
  std::vector<RetiredBuffer> retired;
  std::vector<StagingChunk> staging;
  int64_t wait_us = 0, retire_us = 0;  // espera de la valla y destrucción de lo retirado
  std::unique_ptr<plume::RenderBuffer> zero_vertices;  // 64 B a cero: vfetch sin parchear (formato 0)
  uint64_t unpatched_inputs = 0;
  // Paso 13: texturas.
  std::array<std::unique_ptr<plume::RenderDescriptorSet>, kTexDims + 1> sets;  // 2D, 3D, cubo, samplers
  std::array<std::vector<uint32_t>, kTexDims> free_descriptors;
  std::array<std::unique_ptr<plume::RenderTexture>, kTexDims> dummy;
  std::array<std::unique_ptr<plume::RenderTextureView>, kTexDims> dummy_view;
  std::unordered_map<uint64_t, GuestTexture> textures;
  Checker checker;
  std::vector<RetiredTexture> retired_textures;
  bool dummies_ready = false;
  // Paso 14: pipelines y draws.
  std::unique_ptr<plume::RenderPipelineLayout> layout;
  std::unordered_map<uint64_t, std::unique_ptr<plume::RenderShader>> modules;  // hash del shader
  std::unordered_map<uint64_t, std::unique_ptr<plume::RenderPipeline>> pipelines;
  std::unordered_map<uint64_t, std::unique_ptr<plume::RenderFramebuffer>> framebuffers;
  SurfKey bound_keys[5];
  SurfKey bound_raw[5];  // claves tal como las enlaza el juego (bound_keys: ya ampliadas por el tiling)
  uint8_t bound_mask = 0;
  // Tiling predicado: entre BeginTiling y EndTiling la GPU repite los draws por bloque con un
  // desplazamiento de ventana; aquí llegan una sola vez, así que las superficies enlazadas al
  // empezar se tratan a tamaño completo (unión de los rectángulos de bloque).
  bool tiling = false;
  SurfKey tile_keys[5];
  uint8_t tile_mask = 0;
  uint32_t tile_width = 0, tile_height = 0;
  uint64_t tiling_expanded = 0;
  // Alias del tiling: la misma EDRAM de un bloque vista sin MSAA (640x720 2x = 640x1440 1x). Se
  // amplía igual y su contenido se trae de la otra vista al usarla. El origen de cada bloque sale
  // del punto de destino (Resolve) o del turno del draw (uno por bloque).
  std::unordered_set<SurfKey, SurfKeyHash> alias_keys;
  std::map<std::pair<uint32_t, bool>, SurfKey> alias_latest;  // (base, profundidad) -> vista al día
  std::array<std::array<int32_t, 4>, kMaxClearRects> tile_rects{};
  uint32_t tile_count = 0, alias_draws = 0;
  std::unordered_set<SurfKey, SurfKeyHash> tiled_keys;  // claves ampliadas: no se modelan en la EDRAM
  const plume::RenderFramebuffer* current_fb = nullptr;
  // Estado ya enlazado en la lista del cuadro (para no repetirlo en cada draw).
  bool sets_bound = false;
  const plume::RenderBuffer* current_ib = nullptr;
  plume::RenderFormat current_ib_format = plume::RenderFormat::UNKNOWN;
  std::array<float, 6> current_viewport{};
  std::array<int32_t, 4> current_scissor{-1, -1, -1, -1};
  const plume::RenderPipeline* current_pipeline = nullptr;
  uint64_t draws_done = 0, draws_skipped_prim = 0, draws_skipped_screen = 0, draws_no_target = 0,
           draws_no_pipeline = 0, pipelines_created = 0, pipeline_us = 0;
  std::array<uint64_t, 16> skipped_prims{};
  // Paso 15: copias de los Resolve en la GPU, por dirección base de la textura de destino. Las
  // lecturas de textura con esa dirección usan la copia (a la escala del renderer) en vez de la
  // memoria del juego.
  struct Resolved {
    std::unique_ptr<plume::RenderTexture> texture;
    std::unique_ptr<plume::RenderTextureView> view;
    uint32_t descriptor = 0, width = 0, height = 0, levels = 1;
    plume::RenderFormat format = plume::RenderFormat::UNKNOWN;
    uint64_t used_frame = 0, checked_frame = 0, sample = 0;
    uint32_t reads = 0, writes = 0;  // ac6_vk_pass_times
    uint32_t guest_base = 0, guest_bytes = 0;  // memoria del juego: si la CPU la reescribe, deja de valer
    std::unique_ptr<plume::RenderFramebuffer> framebuffer;  // solo los de profundidad (se dibujan)
    bool swap_rb = false;  // el resolve intercambia R y B (formato A8R8G8B8 de D3D)
    // Vistas con otro swizzle que el natural: (swizzle, vista, descriptor).
    struct SwizzleView {
      uint32_t swizzle, descriptor;
      std::unique_ptr<plume::RenderTextureView> view;
    };
    std::vector<SwizzleView> views;
  };
  std::unordered_map<uint32_t, Resolved> resolved;
  // Resolve de profundidad: pase propio que lee la muestra 0 y la escribe en R32_FLOAT.
  struct DepthPass {
    bool tried = false, ok = false;
    std::unique_ptr<plume::RenderShader> vs, ps[2];  // [0] sin MSAA, [1] con MSAA
    std::unique_ptr<plume::RenderPipelineLayout> layout;
    std::unique_ptr<plume::RenderDescriptorSet> set;  // una textura por imagen (por su índice)
    std::unique_ptr<plume::RenderPipeline> pipeline[2];
    std::unique_ptr<plume::RenderPipelineLayout> transfer_layout;
  } depth_pass;
  // E1.1: rampa de gamma del juego aplicada a la imagen presentada (antes la aplicaba D3D12).
  struct GammaPass {
    bool tried = false, ok = false;
    std::unique_ptr<plume::RenderShader> ps;
    std::unique_ptr<plume::RenderPipelineLayout> layout;
    std::unique_ptr<plume::RenderDescriptorSet> ramp_set;  // conjunto 1: la rampa (el 0 es sets[0])
    std::unique_ptr<plume::RenderBuffer> ramp;               // kSlots copias de 256 + 384 palabras
    uint32_t* ramp_map = nullptr;
    std::unique_ptr<plume::RenderPipeline> pipeline[2];      // [0] R8G8B8A8, [1] R10G10B10A2
    std::unique_ptr<plume::RenderTexture> target;
    std::unique_ptr<plume::RenderFramebuffer> fb;
    uint32_t w = 0, h = 0;
    plume::RenderFormat format = plume::RenderFormat::UNKNOWN;
    uint64_t generation = 0, frames = 0, logged = 0;
    uint32_t table[256] = {}, pwl[384] = {};
    static constexpr uint32_t kSlots = 8, kWords = 256 + 384;
  } gamma;
  std::unordered_map<uint64_t, std::unique_ptr<plume::RenderPipeline>> transfer_pipelines;
  std::unordered_map<uint32_t, std::unique_ptr<plume::RenderShader>> transfer_shaders;
  std::vector<std::pair<std::unique_ptr<plume::RenderFramebuffer>, uint64_t>> retired_framebuffers;
  uint64_t resolve_depth = 0;
  uint64_t resolve_overwritten = 0, resolve_copies = 0, resolve_skipped_depth = 0, resolve_bad_dest = 0, tex_from_resolve = 0;
  // Paso 17: volcado de la imagen presentada (lectura de vuelta tras salir su cuadro).
  struct Dump {
    std::unique_ptr<plume::RenderBuffer> buffer;
    uint64_t frame = 0;
    uint32_t width = 0, height = 0, row = 0;
    plume::RenderFormat format = plume::RenderFormat::UNKNOWN;
    std::string name;
  };
  std::vector<Dump> dumps;
  bool terrain_hd = false, trail_mask = false;
  bool marker_quads = false;  // pantalla ancha: estrechar los marcadores de este draw  // arreglos del draw actual
  // FSR 3.1 temporal (lo aplica D3D12 al presentar): jitter, matrices y fuentes del cuadro.
  bool jitter_on = false;
  bool fsr_frame = false;  // se captura la interfaz aparte
  float jitter_x = 0, jitter_y = 0;
  present::FsrFrame fsr;
  uint32_t fsr_depth = 0, fsr_color[2] = {};  // direcciones de los resolves
  std::unordered_map<uint32_t, std::pair<uint64_t, bool>> fsr_matrix;  // VS -> si usa c218-c221
  // Draw repetido en otro destino que se graba más tarde, en bloque (intercalados con los de la escena
  // cambiaban de destino dos veces cada uno).
  struct PendingDraw {
    plume::RenderPipeline* pipeline;
    std::array<float, 6> viewport;
    std::array<int32_t, 4> scissor;
    uint64_t constants[3];
    const plume::RenderBuffer* indices;  // nullptr: sin índices
    plume::RenderFormat format;
    uint32_t count, start;
    int32_t base;
  };
  // Interfaz aparte: escena antes de dibujarla y capa en la que se repiten sus draws.
  struct HudLayer {
    std::unique_ptr<plume::RenderTexture> scene, layer;
    std::unique_ptr<plume::RenderFramebuffer> fb;
    uint32_t scene_w = 0, scene_h = 0, w = 0, h = 0;
    plume::RenderFormat scene_format = plume::RenderFormat::UNKNOWN;
    const Image* image = nullptr;  // superficie de la interfaz (nullptr: aún no ha empezado)
    bool valid = false, closed = false;
    uint32_t front = 0;            // destino del resolve final
    uint32_t draws = 0, failed_logs = 0;
    const char* why = nullptr;     // último motivo para descartarla
    uint32_t why_blend = 0, why_depth = 0;
    std::vector<PendingDraw> pending;  // hasta el siguiente resolve
  } hud;
  // Objetos que se mueven: número y profundidad por píxel.
  struct ObjectIds {
    bool tried = false, ok = false, used = false;
    std::unique_ptr<plume::RenderShader> ps;
    std::unique_ptr<plume::RenderTexture> color, depth;
    std::unique_ptr<plume::RenderFramebuffer> fb;
    uint32_t w = 0, h = 0;
    std::shared_ptr<const std::unordered_set<uint64_t>> keys;
    bool draw = false;
    uint64_t draw_key = 0;
    uint32_t draws = 0;
    std::unordered_map<uint64_t, uint32_t> numbers;  // matriz -> número
    std::array<float, 16> draw_matrix{};
    // Se graban juntos al acabar el cuadro.
    std::vector<PendingDraw> pending;
  } ids;
  bool present_frame = false, present_copied = false;  // el cuadro lleva la copia para el presentador
  // Depuración: traza de un cuadro entero (superficies, draws, borrados y resolves).
  bool trace = false, trace_done = false;
  std::string trace_target;
  std::string trace_dir;   // carpeta de los volcados por paso del cuadro de la traza
  uint32_t trace_seq = 0;
  uint32_t trace_draws = 0, trace_skipped = 0;
  std::string trace_log;
  double last_dump = -1e9;
  std::unordered_map<uint64_t, uint32_t> sampler_index;
  std::vector<std::unique_ptr<plume::RenderSampler>> samplers;
  std::array<uint32_t, 4 * 32> vertex_fetch{};  // dirección, bytes y zancada/desplazamiento de cada vfetch
  uint32_t vertex_fetches = 0, rect_vertices = 0;
  bool tex_scaled = false;  // la última textura de GetTexture es una imagen dibujada (a la escala)
  std::array<uint32_t, 32> vertex_info{}, texture_info{};  // g_VertexInfo y g_TextureInfo
  uint32_t alpha_func = 0;
  float alpha_ref = 0, color_scale = 1;
  std::array<float, 6> point{};  // g_Point y g_PointLimits
  std::array<uint32_t, 4 * 32> draw_tex{};  // índices 2D, 3D, cubo (32 cada uno) y samplers
  std::array<uint32_t, 4 * 32> last_tex{};
  int64_t tex_us[6] = {};  // texturas nuevas: huella, remasterización, reserva, destilado, copia, creación (µs)
  uint64_t tex_sampled = 0, tex_uploaded_bytes = 0, tex_hashed_bytes = 0, tex_created = 0, tex_bad = 0,
           tex_unsupported = 0, tex_binds = 0;
  std::vector<VertexBinding> draw_bindings;
  std::vector<uint8_t> untile_scratch;
  std::vector<uint8_t> rect_scratch;  // listas de rectángulos ya ampliadas (antes de ir al anillo)
  uint64_t rect_draws = 0;
  std::vector<uint8_t> rect_corners;  // esquina del ángulo recto de cada rectángulo del draw
  std::vector<VertexAttribute> draw_attributes;
  uint32_t draw_index_offset = 0;  // bytes en el anillo de índices
  uint64_t draw_index_guest = 0;   // dirección física del primer índice en la memoria del juego
  bool draw_index_32 = false, draw_vertices_ok = false;
  uint64_t vb_ring_bytes = 0, vb_ring_overflows = 0, vb_created = 0;
  std::unordered_map<uint64_t, std::pair<uint64_t, uint64_t>> ring_by_key;  // bytes y veces
  uint64_t vb_uploaded_bytes = 0, vb_hashed_bytes = 0, vb_hash_us = 0, ib_bytes = 0,
           draws_vertices_ok = 0, draws_no_vs = 0, draws_bad_fetch = 0, draws_bad_format = 0,
           index_overflows = 0;
  uint64_t busy_us = 0;       // tiempo del hilo de grabación procesando órdenes
  // Medida por partes del hilo (ns acumulados): estado, texturas, constantes, vértices, grabación
  // del draw y el resto de órdenes (enlaces, borrados, resolves, cuadro).
  uint64_t prof_us[6] = {};
  // Shaders ya traducidos por objeto (sin el mutex de shaders::FindObject en cada draw). Se vacía
  // cuando el juego crea un shader (la dirección del objeto puede reutilizarse).
  std::unordered_map<uint32_t, std::shared_ptr<const shaders::Translated>> shader_cache;
  std::array<std::pair<uint32_t, const shaders::Translated*>, 256> shader_memo{};  // delante de shader_cache
  uint64_t rec_ns[6] = {};  // RecordDraw: preparación, clave+pipeline, destino, enlaces, draw, total sin dibujar
  uint64_t prof_tick = 0;
  bool lost = false;          // dispositivo perdido: no se graba nada más
  std::chrono::steady_clock::time_point last_report = std::chrono::steady_clock::now();

  plume::RenderCommandList& List() { return *slots[slot].list; }
};

Renderer* g_r = nullptr;
}  // namespace

// E1: el dispositivo del renderer, para la composición (ac6_vk_compose.cpp).
plume::RenderDevice* PlumeDevice() { return g_r && g_r->device ? g_r->device.get() : nullptr; }

namespace {
std::thread g_thread;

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
  img->texture = r.device->createTexture(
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
  r.index.emplace(k, img->index);
  r.images.push_back(std::move(img));
  return r.images.back().get();
}

Image* Lookup(Renderer& r, const SurfKey& k) {
  auto it = r.index.find(k);
  if (it != r.index.end()) return it->second == ~0u ? nullptr : r.images[it->second].get();
  return GetImage(r, k);
}

// Paso 16: trae a `dst` las filas de EDRAM que comparte con `src`. Solo entre superficies del
// mismo formato, pitch y MSAA (la reinterpretación entre formatos queda para más adelante).
uint64_t g_surface_copies = 0, g_surface_skipped = 0;
void ClearImage(Renderer& r, Image& img, const Cmd& c, bool clear_depth, bool clear_stencil);
uint64_t g_surface_clears = 0;
bool TransferTiles(Renderer& r, Image& dst, Image& src, const std::vector<uint32_t>& tiles);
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

// Dibujo en una superficie: si sus bloques de EDRAM los escribió otra, se trae ese contenido (una
// copia por origen, paso 16), salvo que se haya borrado antes.
bool PrepareDepthPass(Renderer& r);
void TraceEvent(Renderer& r, const std::string& what);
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

const char kTransferHlsl[] = R"(
struct P { uint index; uint dp; uint sp; int delta; uint dms; uint sms; uint dk; uint sk; float scale; uint direct; };
[[vk::push_constant]] P g_P;
#if SRC_MS
[[vk::binding(0, 0)]] Texture2DMS<float4> g_Src[] : register(t0, space0);
#else
[[vk::binding(0, 0)]] Texture2D<float4> g_Src[] : register(t0, space0);
#endif
uint To20e4(float f) {
  f = saturate(f * 0.5) * 2.0;
  uint u = asuint(f);
  if (f >= 1.99999988) return 0xFFFFFF;
  if (u < 0x38800000) {
    uint shift = min(113 - (u >> 23), 24);
    u = (0x800000 | (u & 0x7FFFFF)) >> shift;
  } else u += 0xC8000000;
  return ((u + 3 + ((u >> 3) & 1)) >> 3) & 0xFFFFFF;
}
float From20e4(uint v) {
  uint e = v >> 20, m = v & 0xFFFFF;
  return e == 0 ? float(m) * exp2(-34.0) : (1.0 + float(m) / 1048576.0) * exp2(float(e) - 15.0);
}
uint U(float v, float m) { return uint(saturate(v) * m + 0.5); }
uint Pack(float4 c, uint k) {
  if (k == 0) return U(c.r, 255) | U(c.g, 255) << 8 | U(c.b, 255) << 16 | U(c.a, 255) << 24;
  if (k == 2) return U(c.r, 1023) | U(c.g, 1023) << 10 | U(c.b, 1023) << 20 | U(c.a, 3) << 30;
  if (k == 4) return (uint(int(clamp(c.r, -1, 1) * 32767)) & 0xFFFF) | uint(int(clamp(c.g, -1, 1) * 32767)) << 16;
  if (k == 6) return f32tof16(c.r) | f32tof16(c.g) << 16;
  if (k == 14) return asuint(c.r);
  if (k == 100) return U(c.r, 16777215.0) << 8;
  if (k == 101) return To20e4(c.r) << 8;
  return 0;
}
float4 Unpack(uint u, uint k) {
  if (k == 0) return float4(u & 255, (u >> 8) & 255, (u >> 16) & 255, u >> 24) / 255.0;
  if (k == 2) return float4((u & 1023) / 1023.0, ((u >> 10) & 1023) / 1023.0, ((u >> 20) & 1023) / 1023.0, (u >> 30) / 3.0);
  if (k == 4) return float4(int(u << 16) >> 16, int(u) >> 16, 0, 0) / 32767.0;
  if (k == 6) return float4(f16tof32(u), f16tof32(u >> 16), 0, 0);
  if (k == 14) return asfloat(u);
  if (k == 100) return float(u >> 8) / 16777215.0;
  if (k == 101) return From20e4(u >> 8);
  return 0;
}
#if DST_DEPTH
float main(float4 pos : SV_Position
#else
float4 main(float4 pos : SV_Position
#endif
#if DST_MS
  , uint s : SV_SampleIndex
#endif
#if DST_DEPTH
  ) : SV_Depth {
#else
  ) : SV_Target {
#endif
#if !DST_MS
  uint s = 0;
#endif
  float2 g = floor(pos.xy) / g_P.scale;
  uint2 gp = uint2(g);
  float2 fr = g - float2(gp);
  uint2 q = gp;
  if (g_P.dms == 1) q.y = gp.y * 2 + (s ^ 1);
  else if (g_P.dms == 2) q = gp * 2 + uint2(s & 1, s >> 1);
  uint2 tile = q / uint2(80, 16), in_tile = q % uint2(80, 16);
  if ((g_P.dk >= 100) != (g_P.sk >= 100)) in_tile.x = (in_tile.x + 40) % 80;
  uint t = uint(int(tile.y * g_P.dp + tile.x) + g_P.delta) & 2047;
  uint2 o = uint2(t % g_P.sp, t / g_P.sp) * uint2(80, 16) + in_tile;
  uint2 sp = o;
  uint ss = 0;
  if (g_P.sms == 1) { sp.y = o.y >> 1; ss = (o.y & 1) ^ 1; }
  else if (g_P.sms == 2) { sp = o >> 1; ss = (o.x & 1) | ((o.y & 1) << 1); }
  int2 at = int2((float2(sp) + fr) * g_P.scale + 0.001);
  // Misma base, pitch y clase: píxel a píxel del anfitrión (con escala, las muestras de un píxel son
  // los píxeles de 2x2 de la otra vista).
  if (g_P.direct) {
    uint2 h = uint2(pos.xy);
    if (g_P.dms == 1) h.y = h.y * 2 + (s ^ 1);
    else if (g_P.dms == 2) h = h * 2 + uint2(s & 1, s >> 1);
    ss = 0;
    if (g_P.sms == 1) { ss = (h.y & 1) ^ 1; h.y >>= 1; }
    else if (g_P.sms == 2) { ss = (h.x & 1) | ((h.y & 1) << 1); h >>= 1; }
    at = int2(h);
  }
  uint w, h;
#if SRC_MS
  uint n;
  g_Src[g_P.index].GetDimensions(w, h, n);
  if (at.x >= int(w) || at.y >= int(h)) discard;
  float4 c = g_Src[g_P.index].Load(at, ss);
#else
  g_Src[g_P.index].GetDimensions(w, h);
  if (at.x >= int(w) || at.y >= int(h)) discard;
  float4 c = g_Src[g_P.index].Load(int3(at, 0));
#endif
  if (g_P.dk != g_P.sk) c = Unpack(Pack(c, g_P.sk), g_P.dk);
#if DST_DEPTH
  return c.r;
#else
  return c;
#endif
}
)";

std::string TransferHlsl(bool dms, bool sms, bool depth) {
  return fmt::format("#define DST_MS {}\n#define SRC_MS {}\n#define DST_DEPTH {}\n", int(dms),
                                               int(sms), int(depth)) + kTransferHlsl;
}


// Trae a `dst` los bloques `tiles` (relativos a su base) cuyo contenido escribió `src`, con la
// disposición de muestras de la EDRAM: sirve entre MSAA, pitch y formatos de 32 bits distintos. El
// stencil no se transfiere.
void PassMark(Renderer& r, const std::string& name);
bool PassTimes();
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
    pipeline = r.device->createGraphicsPipeline(d);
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
  if (!r.trace_done && (trace_at > 0 ? t > trace_at : ac6::autotest::FlyingForCaptures() && t > 120)) {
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

// Liberar memoria de la tarjeta puede tardar cientos de ms: en un hilo aparte.
struct Trash {
  struct Item {
    std::unique_ptr<plume::RenderBuffer> buffer;
    std::unique_ptr<plume::RenderTexture> texture;
    std::unique_ptr<plume::RenderTextureView> view;  // se destruye antes que la textura
  };
  std::mutex mutex;
  std::condition_variable cv;
  std::vector<Item> items;
  std::thread thread;
  bool stop = false;
  void Add(Item&& item) {
    std::lock_guard lock(mutex);
    items.push_back(std::move(item));
    if (!thread.joinable()) thread = std::thread([this] { Run(); });
    cv.notify_one();
  }
  void Run() {
    std::unique_lock lock(mutex);
    while (!stop) {
      cv.wait(lock, [this] { return stop || !items.empty(); });
      std::vector<Item> now = std::move(items);
      items.clear();
      lock.unlock();
      now.clear();
      lock.lock();
    }
  }
  void Stop() {
    {
      std::lock_guard lock(mutex);
      stop = true;
    }
    cv.notify_one();
    if (thread.joinable()) thread.join();
    items.clear();
    stop = false;
  }
};
Trash g_trash;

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
  if (n) ModelWrite(r, img);  // parcial: lo demás sigue siendo lo que había
  else if (!r.tiled_keys.count(img.key)) TakeTiles(r, img, nullptr);
  else if (r.tiling) r.alias_latest[{img.key.base, img.key.depth}] = img.key;
  plume::RenderCommandList& list = r.List();
  Transition(r, img, img.key.depth ? plume::RenderTextureLayout::DEPTH_WRITE
                                   : plume::RenderTextureLayout::COLOR_WRITE);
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

void CopySwapped(uint8_t* dst, const uint8_t* src, size_t bytes, uint32_t endian);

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
  // Anisotropía de los ajustes: solo texturas con mips y filtro lineal, como en el motor D3D12.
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

thread_local std::vector<uint8_t> r_scratch;
// Reparte [0, count) en tandas entre los núcleos (solo merece la pena con bastantes datos).
template <typename F>
void ParallelBands(uint32_t count, uint32_t band, uint64_t bytes, F&& fn) {
  if (bytes < 256 * 1024 || count <= band) {
    fn(0u, count);
    return;
  }
  std::vector<uint32_t> starts;
  for (uint32_t i = 0; i < count; i += band) starts.push_back(i);
#if defined(_LIBCPP_VERSION)
  // libc++ (llvm-mingw) no tiene std::execution::par: mismos tramos repartidos entre hilos.
  const uint32_t workers = std::max(1u, std::min<uint32_t>(uint32_t(starts.size()),
                                                           std::thread::hardware_concurrency()));
  std::atomic<size_t> next{0};
  auto work = [&] {
    for (size_t k; (k = next.fetch_add(1)) < starts.size();)
      fn(starts[k], std::min(starts[k] + band, count));
  };
  std::vector<std::thread> threads;
  for (uint32_t w = 1; w < workers; ++w) threads.emplace_back(work);
  work();
  for (auto& t : threads) t.join();
#else
  std::for_each(std::execution::par, starts.begin(), starts.end(),
                [&](uint32_t i) { fn(i, std::min(i + band, count)); });
#endif
}
// Tamaños de una textura del juego y de sus niveles.
struct TextureShape {
  uint32_t width, height, depth, layers;  // del nivel 0
  uint32_t levels;                        // niveles que se suben (desde el 0)
  uint32_t base_address, mip_address;     // físicas; 0: sin nivel base o sin mips
  rex::graphics::texture_util::TextureGuestLayout layout;
};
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

// Aplica la gamma del juego a la imagen que se va a presentar. nullptr: no se aplica (D3D12 lo hará).
plume::RenderTexture* ApplyGamma(Renderer& r, Renderer::Resolved& src) {
  if (!REXCVAR_GET(ac6_vk_gamma) || rex::graphics::ac6fsr::Active())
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
    g.target = r.device->createTexture(plume::RenderTextureDesc::ColorTarget(src.width, src.height, src.format));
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

// Zona que copia un Resolve, en píxeles del juego: rectángulo de origen y punto de destino.
struct ResolveArea { int32_t sx, sy, dx, dy, w, h; };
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

uint64_t SampleHash(const uint8_t* p, uint32_t size);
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
  d.used_frame = r.frame_number;
  constexpr auto kFormat = plume::RenderFormat::R32_FLOAT;
  const uint32_t gw = f.size_2d.width + 1, gh = f.size_2d.height + 1;
  const uint32_t dw = std::max(1u, uint32_t(std::lround(gw * Scale()))), dh = std::max(1u, uint32_t(std::lround(gh * Scale())));
  const ResolveArea area = AreaOf(AliasResolve(r, c, *src), *src, gw, gh);
  if (area.w <= 0 || area.h <= 0) return true;
  if (!d.texture || d.width != dw || d.height != dh || d.format != kFormat) {
    RetireResolved(r, d);
    if (r.free_descriptors[0].empty()) return true;
    d.swap_rb = false;
    d.texture = r.device->createTexture(plume::RenderTextureDesc::ColorTarget(dw, dh, kFormat));
    if (!d.texture) return true;
    d.view = d.texture->createTextureView(plume::RenderTextureViewDesc::Texture2D(kFormat));
    const plume::RenderTexture* attachments[1] = {d.texture.get()};
    d.framebuffer = r.device->createFramebuffer(plume::RenderFramebufferDesc(attachments, 1, nullptr));
    d.width = dw;
    d.height = dh;
    d.format = kFormat;
    d.descriptor = r.free_descriptors[0].back();
    r.free_descriptors[0].pop_back();
    r.sets[0]->setTexture(d.descriptor, d.texture.get(), plume::RenderTextureLayout::SHADER_READ, d.view.get());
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
  d.used_frame = r.frame_number;
  const uint32_t fw = f.size_2d.width + 1, fh = f.size_2d.height + 1;
  const double sc = Scale();
  const uint32_t tw = ScaledTexels(fw, sc), th = ScaledTexels(fh, sc);
  const uint32_t max_levels = uint32_t(std::bit_width(std::max(tw, th)));
  const uint32_t levels = std::min<uint32_t>(f.mip_address ? uint32_t(f.mip_max_level) + 1 : 1, max_levels);
  if (level >= std::max(levels, d.levels)) return;
  const uint32_t gw = std::max(fw >> level, 1u), gh = std::max(fh >> level, 1u);
  const uint32_t dw = std::max(tw >> level, 1u), dh = std::max(th >> level, 1u);
  const ResolveArea area = AreaOf(AliasResolve(r, c, *src), *src, gw, gh);
  if (PassTimes()) {
    PassMark(r, fmt::format("resolve {}", Describe(src->key)));
    if (!d.reads && d.writes) ++r.unread[fmt::format("{:08X} {}x{} <- {}", base, fw, fh, Describe(src->key))];
    d.reads = 0;
    ++d.writes;
  }
  if (area.w <= 0 || area.h <= 0) return;
  if (!d.texture || d.width != tw || d.height != th || d.format != src->format || d.levels < levels) {
    RetireResolved(r, d);
    if (r.free_descriptors[0].empty()) return;
    d.texture = r.device->createTexture(plume::RenderTextureDesc::Texture2D(tw, th, levels, src->format));
    if (!d.texture) return;
    d.view = d.texture->createTextureView(plume::RenderTextureViewDesc::Texture2D(src->format));
    d.width = tw;
    d.height = th;
    d.levels = levels;
    d.format = src->format;
    d.descriptor = r.free_descriptors[0].back();
    r.free_descriptors[0].pop_back();
    r.sets[0]->setTexture(d.descriptor, d.texture.get(), plume::RenderTextureLayout::SHADER_READ, d.view.get());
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

const shaders::Translated* FindShader(Renderer& r, uint32_t object);
uint32_t Reg(const Renderer& r, uint32_t reg);
float RegF(const Renderer& r, uint32_t reg);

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
  auto vk_format = TextureFormatOf(uint32_t(f.format));
  if (vk_format && (f.dword_0 & 0xC) == 0x4) {  // X con signo: formato con signo del anfitrión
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
    if (((key ^ r.frame_number) & (r.frame_number - t.changed_frame > 600 ? 15 : 7)) == 0)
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
  uint64_t hash = base_size ? XXH3_64bits(guest, base_size) : 0;
  if (mip_size) hash = XXH3_64bits_withSeed(guest_mips, mip_size, hash);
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
    if (remaster::Active()) hd = remaster::Find(content, width, height, uint32_t(f.mip_max_level) + 1, uint32_t(f.format));
    if (hd && (DxgiOf(*vk_format) != hd->dxgi_format || hd->mips.size() != shape.levels)) {
      static std::unordered_set<uint64_t> s_bad;
      if (s_bad.size() < 16 && s_bad.insert(content).second)
        REXLOG_WARN("AC6 VK remaster: {:016X} no cuadra (DXGI {} y {}; {} y {} niveles)", content, hd->dxgi_format,
                    DxgiOf(*vk_format), hd->mips.size(), shape.levels);
      hd.reset();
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
  for (uint32_t l = 0; !hd && l < shape.levels; ++l)
    if (l || base_size) UntileLevel(f, shape, dim, l, *info, fill + offsets[l]);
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
  auto desc = dim == 1 ? plume::RenderTextureDesc::Texture3D(width, height, shape.depth, shape.levels, *vk_format)
                       : plume::RenderTextureDesc::Texture2D(out_width, out_height, shape.levels, *vk_format);
  desc.arraySize = layers;
  if (cube) desc.flags = plume::RenderTextureFlag::CUBE;
  t.texture = r.device->createTexture(desc);
  if (!t.texture) {
    ++r.tex_bad;
    return 0;
  }
  plume::RenderTextureViewDesc vd = cube ? plume::RenderTextureViewDesc::TextureCube(*vk_format)
                                    : dim == 1 ? plume::RenderTextureViewDesc::Texture3D(*vk_format)
                                         : plume::RenderTextureViewDesc::Texture2D(*vk_format);
  const uint32_t sw = (f.dword_3 >> 1) & 0xFFF;
  vd.componentMapping = plume::RenderComponentMapping(SwizzleOf(sw), SwizzleOf(sw >> 3), SwizzleOf(sw >> 6),
                                                      SwizzleOf(sw >> 9));
  t.view = t.texture->createTextureView(vd);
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
  ++r.tex_created;
  tex_lap(5);
  return t.descriptor;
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

// Paso 14: los draws se graban de verdad (se puede apagar para aislar fallos).
#define kDrawEnabled REXCVAR_GET(ac6_vk_draws)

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

plume::RenderBlend BlendOf(uint32_t f) {
  using B = plume::RenderBlend;
  switch (f) {
    case 0: return B::ZERO;
    case 1: return B::ONE;
    case 4: return B::SRC_COLOR;
    case 5: return B::INV_SRC_COLOR;
    case 6: return B::SRC_ALPHA;
    case 7: return B::INV_SRC_ALPHA;
    case 8: return B::DEST_COLOR;
    case 9: return B::INV_DEST_COLOR;
    case 10: return B::DEST_ALPHA;
    case 11: return B::INV_DEST_ALPHA;
    case 12: case 14: return B::BLEND_FACTOR;
    case 13: case 15: return B::INV_BLEND_FACTOR;
    case 16: return B::SRC_ALPHA_SAT;
    default: return B::ONE;
  }
}
plume::RenderBlendOperation BlendOpOf(uint32_t f) {
  using O = plume::RenderBlendOperation;
  switch (f) {
    case 1: return O::SUBTRACT;
    case 2: return O::MIN;
    case 3: return O::MAX;
    case 4: return O::REV_SUBTRACT;
    default: return O::ADD;
  }
}
plume::RenderComparisonFunction CompareOf(uint32_t f) {
  using C = plume::RenderComparisonFunction;
  static constexpr C k[] = {C::NEVER, C::LESS, C::EQUAL, C::LESS_EQUAL, C::GREATER, C::NOT_EQUAL,
                            C::GREATER_EQUAL, C::ALWAYS};
  return k[f & 7];
}
plume::RenderStencilOp StencilOpOf(uint32_t f) {
  using S = plume::RenderStencilOp;
  static constexpr S k[] = {S::KEEP, S::ZERO, S::REPLACE, S::INCREMENT_AND_CLAMP, S::DECREMENT_AND_CLAMP,
                            S::INVERT, S::INCREMENT_AND_WRAP, S::DECREMENT_AND_WRAP};
  return k[f & 7];
}

plume::RenderShader* GetModule(Renderer& r, const shaders::Translated& t) {
  auto& m = r.modules[t.hash];
  if (!m && !t.spirv.empty())
    m = r.device->createShader(t.spirv.data(), t.spirv.size() * 4, "main", plume::RenderShaderFormat::SPIRV);
  return m.get();
}

plume::RenderPrimitiveTopology TopologyOf(uint32_t prim, bool terrain_hd) {
  using T = plume::RenderPrimitiveTopology;
  switch (prim) {
    case 2: return T::LINE_LIST;
    case 3: return T::LINE_STRIP;
    case 5: return terrain_hd ? T::TRIANGLE_LIST : T::TRIANGLE_FAN;
    case 6: return T::TRIANGLE_STRIP;
    default: return T::TRIANGLE_LIST;
  }
}

// Pipeline de una clave (ver Draw): solo depende de ella y de los módulos, para poder precrearlo.
constexpr size_t kPipelineWords = 14;
std::unique_ptr<plume::RenderPipeline> BuildPipeline(plume::RenderDevice* device, plume::RenderPipelineLayout* layout,
                                                     const uint64_t* kw, plume::RenderShader* vsm,
                                                     plume::RenderShader* psm) {
  const uint32_t blend = uint32_t(kw[3]), mode = uint32_t(kw[5]) & 7, depth_control = uint32_t(kw[8]);
  const uint32_t color_mask = uint32_t(kw[9]) & 0xF, spec = uint32_t(kw[10]);
  const bool color = kw[6] != 0, depth = kw[7] != 0;
  const float offset_scale = std::bit_cast<float>(uint32_t(kw[13]));
  const float offset = std::bit_cast<float>(uint32_t(kw[13] >> 32));
  plume::RenderGraphicsPipelineDesc d;
  d.pipelineLayout = layout;
  d.vertexShader = vsm;
  d.pixelShader = psm;
  d.primitiveTopology = TopologyOf(uint32_t(kw[2] & 0xFF), (kw[2] >> 8) != 0);
  d.depthBias = int32_t(std::lround(offset * 16777216.0f));
  d.slopeScaledDepthBias = offset_scale;
  for (uint32_t i = 0; i < 4; ++i)
    d.blendFactor[i] = std::bit_cast<float>(uint32_t(kw[11 + i / 2] >> (32 * (i & 1))));
  // PA_SU_SC_MODE_CNTL: bit 0 descarta las caras delanteras, bit 1 las traseras; bit 2: las
  // delanteras van en el sentido de las agujas del reloj.
  d.cullMode = (mode & 3) == 1 ? plume::RenderCullMode::FRONT
             : (mode & 3) == 2 ? plume::RenderCullMode::BACK
                               : plume::RenderCullMode::NONE;
  d.frontFace = (mode & 4) ? plume::RenderFrontFace::CLOCKWISE : plume::RenderFrontFace::COUNTER_CLOCKWISE;
  // PA_CL_CLIP_CNTL bit 16 (CLIP_DISABLE): sin recorte (tampoco en Z).
  d.depthClipEnabled = ((kw[9] >> 8) & 1) == 0;
  d.multisampling = plume::RenderMultisampling(plume::RenderSampleCounts(1u << uint32_t(kw[5] >> 8)));
  if (color) {
    d.renderTargetCount = 1;
    d.renderTargetFormat[0] = plume::RenderFormat(kw[6]);
    plume::RenderBlendDesc& b = d.renderTargetBlend[0];
    b.srcBlend = BlendOf(blend & 0x1F);
    b.blendOp = BlendOpOf((blend >> 5) & 7);
    b.dstBlend = BlendOf((blend >> 8) & 0x1F);
    b.srcBlendAlpha = BlendOf((blend >> 16) & 0x1F);
    b.blendOpAlpha = BlendOpOf((blend >> 21) & 7);
    b.dstBlendAlpha = BlendOf((blend >> 24) & 0x1F);
    b.blendEnabled = (blend & 0x1FFF1FFF) != 0x00010001;
    b.renderTargetWriteMask = uint8_t(color_mask);
  }
  if (depth) {
    d.depthTargetFormat = plume::RenderFormat(kw[7]);
    d.depthEnabled = (depth_control & 2) != 0;
    d.depthWriteEnabled = (depth_control & 4) != 0;
    d.depthFunction = CompareOf(depth_control >> 4);
    d.stencilEnabled = (depth_control & 1) != 0;
    const uint32_t ref_mask = uint32_t(kw[8] >> 32);  // RB_STENCILREFMASK
    d.stencilReference = ref_mask & 0xFF;
    d.stencilReadMask = (ref_mask >> 8) & 0xFF;
    d.stencilWriteMask = (ref_mask >> 16) & 0xFF;
    d.stencilFrontFace.compareFunction = CompareOf(depth_control >> 8);
    d.stencilFrontFace.failOp = StencilOpOf(depth_control >> 11);
    d.stencilFrontFace.passOp = StencilOpOf(depth_control >> 14);
    d.stencilFrontFace.depthFailOp = StencilOpOf(depth_control >> 17);
    d.stencilBackFace = d.stencilFrontFace;
    if (depth_control & 0x80) {
      d.stencilBackFace.compareFunction = CompareOf(depth_control >> 20);
      d.stencilBackFace.failOp = StencilOpOf(depth_control >> 23);
      d.stencilBackFace.passOp = StencilOpOf(depth_control >> 26);
      d.stencilBackFace.depthFailOp = StencilOpOf(depth_control >> 29);
    }
  }
  const plume::RenderSpecConstant sc(0, spec);
  d.specConstants = &sc;
  d.specConstantsCount = 1;
  return device->createGraphicsPipeline(d);
}

// Claves usadas, en disco: en cada arranque unos hilos crean los pipelines en cuanto sus shaders están
// traducidos, para que no se creen a mitad del vuelo. Registro: las 14 palabras de la clave.
struct PipelineStore {
  std::mutex mutex;
  std::unordered_map<uint64_t, std::unique_ptr<plume::RenderPipeline>> ready;
  std::unordered_set<uint64_t> known, taken;
  std::vector<std::array<uint64_t, kPipelineWords>> pending;
  std::unordered_map<uint64_t, std::unique_ptr<plume::RenderShader>> modules;
  std::vector<std::thread> threads;
  std::thread preload;                   // lee del disco o del pack los shaders de las claves
  std::atomic<bool> preloading{false};
  std::atomic<uint32_t> preloaded{0}, missing{0};
  std::atomic<bool> saved{false};
  std::atomic<bool> stop{false};
  std::atomic<uint32_t> built{0}, used{0}, busy{0};
  FILE* file = nullptr;
};
PipelineStore g_pipes;
constexpr uint64_t kPipelineMagic = 0x31304B5650364341ull;  // "AC6PVK01"

std::unique_ptr<plume::RenderPipeline> TakePrebuilt(uint64_t key) {
  std::lock_guard lock(g_pipes.mutex);
  g_pipes.taken.insert(key);
  const auto it = g_pipes.ready.find(key);
  if (it == g_pipes.ready.end()) return nullptr;
  auto p = std::move(it->second);
  g_pipes.ready.erase(it);
  ++g_pipes.used;
  return p;
}

// Pipelines de las pasadas extra de los escaladores (HUD aparte e identificadores de objetos): se crean en
// un hilo y, hasta que están, esa pasada se salta. Crearlos al momento paraba el vuelo hasta 80 ms.
struct AsyncPipelines {
  struct Job {
    uint64_t key;
    std::array<uint64_t, kPipelineWords> kw;
    plume::RenderShader *vs, *ps;
  };
  std::mutex mutex;
  std::condition_variable cv;
  std::vector<Job> jobs;
  std::unordered_set<uint64_t> asked;
  std::unordered_map<uint64_t, std::unique_ptr<plume::RenderPipeline>> ready;
  std::thread thread;
  bool stop = false;
};
AsyncPipelines g_async_pipes;

std::unique_ptr<plume::RenderPipeline> AsyncPipeline(plume::RenderDevice* device, plume::RenderPipelineLayout* layout,
                                                     uint64_t key, const uint64_t* kw, plume::RenderShader* vs,
                                                     plume::RenderShader* ps) {
  AsyncPipelines& a = g_async_pipes;
  std::lock_guard lock(a.mutex);
  if (const auto it = a.ready.find(key); it != a.ready.end()) {
    auto p = std::move(it->second);
    a.ready.erase(it);
    return p;
  }
  if (a.stop || !vs || !a.asked.insert(key).second) return nullptr;
  AsyncPipelines::Job job{key, {}, vs, ps};
  std::copy(kw, kw + kPipelineWords, job.kw.begin());
  a.jobs.push_back(job);
  if (!a.thread.joinable())
    a.thread = std::thread([device, layout] {
      AsyncPipelines& q = g_async_pipes;
      std::unique_lock guard(q.mutex);
      for (;;) {
        q.cv.wait(guard, [&] { return q.stop || !q.jobs.empty(); });
        if (q.stop) return;
        const AsyncPipelines::Job j = q.jobs.front();
        q.jobs.erase(q.jobs.begin());
        guard.unlock();
        auto p = BuildPipeline(device, layout, j.kw.data(), j.vs, j.ps);
        guard.lock();
        if (p) q.ready[j.key] = std::move(p);
      }
    });
  a.cv.notify_one();
  return nullptr;
}

void StopAsyncPipelines() {
  {
    std::lock_guard lock(g_async_pipes.mutex);
    g_async_pipes.stop = true;
  }
  g_async_pipes.cv.notify_all();
  if (g_async_pipes.thread.joinable()) g_async_pipes.thread.join();
  g_async_pipes.ready.clear();
}

void RecordPipeline(uint64_t key, const uint64_t* kw) {
  std::lock_guard lock(g_pipes.mutex);
  if (!g_pipes.file || !g_pipes.known.insert(key).second) return;
  std::fwrite(kw, 8, kPipelineWords, g_pipes.file);
  std::fflush(g_pipes.file);
}

void SavePipelineCache(plume::RenderDevice* device, bool destroy);
void PipelineWorker(plume::RenderDevice* device, plume::RenderPipelineLayout* layout) {
  SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
  auto module = [&](const shaders::Translated& t) -> plume::RenderShader* {
    std::lock_guard lock(g_pipes.mutex);
    auto& m = g_pipes.modules[t.hash];
    if (!m && !t.spirv.empty())
      m = device->createShader(t.spirv.data(), t.spirv.size() * 4, "main", plume::RenderShaderFormat::SPIRV);
    return m.get();
  };
  uint32_t waited = 0;
  while (!g_pipes.stop) {
    std::array<uint64_t, kPipelineWords> kw{};
    std::shared_ptr<const shaders::Translated> vs, ps;
    bool found = false, save = false;
    {
      std::lock_guard lock(g_pipes.mutex);
      if (g_pipes.pending.empty()) {
        save = g_pipes.built.load() && !g_pipes.saved.exchange(true);
        if (!save) return;
      }
      for (size_t i = 0; i < g_pipes.pending.size(); ++i) {
        const auto& c = g_pipes.pending[i];
        vs = shaders::Find(c[0]);
        ps = c[1] ? shaders::Find(c[1]) : nullptr;
        if (!vs || !vs->ok || (c[1] && (!ps || !ps->ok))) continue;
        kw = c;
        g_pipes.pending[i] = g_pipes.pending.back();
        g_pipes.pending.pop_back();
        found = true;
        break;
      }
    }
    if (save) {
      SavePipelineCache(device, false);
      if (!g_pipes.preloading) shaders::DropPreloaded();
      return;
    }
    if (!found) {
      // Shaders que el juego aún no ha creado: cada 2 s, durante 10 minutos.
      for (int i = 0; i < 20 && !g_pipes.stop; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(100));
      if (++waited > 300) return;
      continue;
    }
    const uint64_t key = XXH3_64bits(kw.data(), kPipelineWords * 8);
    {
      std::lock_guard lock(g_pipes.mutex);
      if (g_pipes.taken.count(key)) continue;
    }
    plume::RenderShader* vsm = module(*vs);
    plume::RenderShader* psm = kw[1] ? module(*ps) : nullptr;
    if (!vsm || (kw[1] && !psm)) continue;
    auto p = BuildPipeline(device, layout, kw.data(), vsm, psm);
    ++g_pipes.built;
    std::lock_guard lock(g_pipes.mutex);
    if (p && !g_pipes.taken.count(key)) g_pipes.ready.emplace(key, std::move(p));
  }
}

// Caché de pipelines del controlador (binario ya compilado para esta tarjeta): los pipelines de
// sesiones anteriores se crean casi al instante.
std::filesystem::path DriverCacheFile() {
  auto path = shaders::PipelineCacheFile();
  return path.empty() ? path : path.replace_filename("vk-driver.bin");
}

void LoadPipelineCache(Renderer& r) {
  std::vector<uint8_t> data;
  const auto path = DriverCacheFile();
  if (FILE* f = path.empty() ? nullptr : _wfopen(path.c_str(), L"rb")) {
    _fseeki64(f, 0, SEEK_END);
    const int64_t size = _ftelli64(f);
    std::rewind(f);
    if (size > 0 && size < (int64_t(512) << 20)) {
      data.resize(size_t(size));
      if (std::fread(data.data(), 1, data.size(), f) != data.size()) data.clear();
    }
    std::fclose(f);
  }
  plume::ac6LoadPipelineCache(r.device.get(), data.data(), data.size());
  REXLOG_WARN("AC6 VK: caché de pipelines del controlador: {} KB; vértices en VRAM: {}", data.size() >> 10, r.gpu_upload ? "sí" : "no");
}

std::mutex g_driver_cache_mutex;
void SavePipelineCache(plume::RenderDevice* device, bool destroy) {
  std::lock_guard lock(g_driver_cache_mutex);
  const auto data = plume::ac6SavePipelineCache(device, destroy);
  const auto path = DriverCacheFile();
  if (data.empty() || path.empty()) return;
  std::error_code ec;
  std::filesystem::create_directories(path.parent_path(), ec);
  // A un archivo aparte y renombrar: un cierre a medias no deja la caché rota.
  auto temp = path;
  temp += ".tmp";
  FILE* f = _wfopen(temp.c_str(), L"wb");
  if (!f) return;
  const bool ok = std::fwrite(data.data(), 1, data.size(), f) == data.size();
  std::fclose(f);
  if (ok) std::filesystem::rename(temp, path, ec);
  else std::filesystem::remove(temp, ec);
}

void StartPipelineStore(Renderer& r) {
  const std::filesystem::path path = shaders::PipelineCacheFile();
  if (path.empty() || !r.layout) return;
  auto load = [](const std::filesystem::path& from) {
    FILE* f = _wfopen(from.c_str(), L"rb");
    if (!f) return false;
    uint64_t magic = 0;
    bool ok = std::fread(&magic, 8, 1, f) == 1 && magic == kPipelineMagic;
    std::array<uint64_t, kPipelineWords> kw;
    while (ok && g_pipes.pending.size() < 20000 && std::fread(kw.data(), 8, kPipelineWords, f) == kPipelineWords) {
      // Archivo dañado: formatos y muestras fuera de rango.
      if (kw[6] > 200 || kw[7] > 200 || (!kw[6] && !kw[7]) || (kw[5] >> 8) > 2 || !kw[0]) continue;
      if (g_pipes.known.insert(XXH3_64bits(kw.data(), kPipelineWords * 8)).second) g_pipes.pending.push_back(kw);
    }
    std::fclose(f);
    return ok;
  };
  const bool valid = load(path);
  const size_t own = g_pipes.pending.size();
  load(shaders::PipelineSeedFile());
  std::error_code ec;
  std::filesystem::create_directories(path.parent_path(), ec);
  g_pipes.file = _wfopen(path.c_str(), valid ? L"ab" : L"wb");
  if (g_pipes.file) {
    if (!valid) std::fwrite(&kPipelineMagic, 8, 1, g_pipes.file);
    for (size_t i = own; i < g_pipes.pending.size(); ++i) std::fwrite(g_pipes.pending[i].data(), 8, kPipelineWords, g_pipes.file);
    std::fflush(g_pipes.file);
  }
  REXLOG_WARN("AC6 VK pipelines: {} por precrear", g_pipes.pending.size());
  // Los shaders de las claves, de la caché en disco o del pack del port: así los pipelines se crean ya al
  // arrancar, sin esperar a que el juego cree cada shader.
  {
    std::vector<std::pair<uint64_t, uint64_t>> wanted;
    wanted.reserve(g_pipes.pending.size());
    for (const auto& kw : g_pipes.pending) wanted.emplace_back(kw[0], kw[1]);
    g_pipes.preloading = true;
    g_pipes.preload = std::thread([wanted = std::move(wanted)] {
      SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
      const auto t0 = std::chrono::steady_clock::now();
      std::unordered_set<uint64_t> seen;
      for (const auto& [vs, ps] : wanted) {
        if (g_pipes.stop) break;
        for (int k = 0; k < 2; ++k) {
          const uint64_t h = k ? ps : vs;
          if (!h || !seen.insert(h).second) continue;
          (shaders::Preload(h, k == 1) ? g_pipes.preloaded : g_pipes.missing)++;
        }
      }
      g_pipes.preloading = false;
      REXLOG_WARN("AC6 VK pipelines: {} shaders precargados ({} sin traducción guardada) en {:.1f} s",
                  g_pipes.preloaded.load(), g_pipes.missing.load(),
                  std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
    });
  }
  const int n = std::clamp(int(std::thread::hardware_concurrency()) / (REXCVAR_GET(ac6_vk_pipelines_only) ? 1 : 4), 1,
                           REXCVAR_GET(ac6_vk_pipelines_only) ? 16 : 4);
  for (int i = 0; i < n && !g_pipes.pending.empty(); ++i)
    g_pipes.threads.emplace_back(PipelineWorker, r.device.get(), r.layout.get());
}

// Precarga (compilador por PC): el juego arranca oculto, crea sus shaders y se precrean los pipelines
// de la semilla; al quedar todo quieto 10 s se cierra el proceso.
void PrecacheAndExit() {
  uint64_t last = 0;
  int still = 0;
  for (int s = 0; s < 1500 && still < 10; ++s) {
    std::this_thread::sleep_for(std::chrono::seconds(1));
    bool idle = false;
    const uint64_t done = shaders::Progress(idle);
    still = idle && done > 0 && done == last ? still + 1 : 0;
    last = done;
  }
  size_t left = 0;
  {
    std::lock_guard lock(g_pipes.mutex);
    left = g_pipes.pending.size();
  }
  if (g_r) SavePipelineCache(g_r->device.get(), false);
  REXLOG_WARN("AC6 precarga Vulkan: {} shaders, {} pipelines creados, {} sin shader; se cierra el juego", last,
              g_pipes.built.load(), left);
  rex::ShutdownLogging();
  TerminateProcess(GetCurrentProcess(), last ? 0 : 1);
}

// Compilador: crea todos los pipelines que tengan sus shaders en el pack o en la caché, sin arrancar el
// juego, guarda la caché del controlador y cierra.
[[noreturn]] void PipelinesOnlyAndExit(Renderer& r) {
  const auto t0 = std::chrono::steady_clock::now();
  uint32_t last = ~0u;
  int still = 0;
  while (still < 6 && std::chrono::steady_clock::now() - t0 < std::chrono::minutes(20)) {
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    const uint32_t built = g_pipes.built.load();
    // Hecho: sin precarga en curso y sin pipelines nuevos en 3 s (los que faltan no tienen shader).
    still = !g_pipes.preloading && built == last ? still + 1 : 0;
    last = built;
  }
  size_t left = 0;
  {
    std::lock_guard lock(g_pipes.mutex);
    left = g_pipes.pending.size();
  }
  SavePipelineCache(r.device.get(), false);
  REXLOG_ERROR("AC6 precarga de pipelines: {} creados en {:.1f} s; {} shaders del pack, {} sin traducción; {} claves sin shader",
               g_pipes.built.load(), std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(),
               g_pipes.preloaded.load(), g_pipes.missing.load(), left);
  rex::ShutdownLogging();
  TerminateProcess(GetCurrentProcess(), g_pipes.built.load() ? 0 : 1);
  std::abort();
}

void StopPipelineStore() {
  StopAsyncPipelines();
  g_pipes.stop = true;
  if (g_pipes.preload.joinable()) g_pipes.preload.join();
  for (auto& t : g_pipes.threads) t.join();
  g_pipes.threads.clear();
  g_pipes.ready.clear();
  g_pipes.modules.clear();
  if (g_pipes.file) std::fclose(g_pipes.file);
  g_pipes.file = nullptr;
}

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
  h.valid = h.closed = false;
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

constexpr uint64_t kProfEvery = 16;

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
      // Diagonal 1-3, como el motor D3D12: cambia la luz por vértice de las nubes.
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
    static uint32_t skip = 0;
    static bool once = false;
    if (!once) {
      once = true;
      skip = uint32_t(std::strtoul(REXCVAR_GET(ac6_vk_skip_ps).c_str(), nullptr, 16));
    }
    if (skip && (r.state[kStatePixelShader] == skip || r.state[kStateVertexShader] == skip)) return;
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
  if (r.jitter_on && prim != 8 && (depth_control & 2) && !((Reg(r, 0x2204) >> 16) & 1)) {
    const float share = float(target.width) / float(1280 * scale);
    const float view = std::abs(vp[2]) / std::max(1.0f, std::abs(vp[3]));
    const bool camera = (share > 0.49f && share < 1.01f) && target.height * 1.7f < target.width * 1.01f &&
                        std::abs(view - 16.0f / 9.0f) < 0.02f;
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
      if (r.hud.closed) why = "draw tras el resolve";
      else if (depth && (z || (depth_control & 4))) why = "profundidad";
      else if (!HudBlend(blend, hud_blend)) why = "mezcla";
      else if ((color_mask & 7) != 7 && (color_mask & 7)) why = "máscara";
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
uint32_t RingVertices(Renderer& r, const uint8_t* guest, uint32_t size, uint32_t endian) {
  FrameSlot& fs = r.slots[r.slot];
  const uint32_t at = (fs.vertices_used + 255) & ~255u;
  if (!fs.vertices_map || size > kVertexRingMax || at + uint64_t(size) > kVertexRing) {
    ++r.vb_ring_overflows;
    return ~0u;
  }
  CopySwapped(fs.vertices_map + at, guest, size, endian);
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
    const uint32_t at = RingVertices(r, pbase + address + from, to - from, endian);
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
      if (((key ^ (key >> 12) ^ r.frame_number) & 3) == 0)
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
    const uint32_t at = RingVertices(r, guest, region, endian);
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

uint32_t ExpandRects(Renderer& r, const Cmd& c);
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

// Terreno a densidad completa (ac6_terrain_hd, como en el motor D3D12): tabla de anillo propia en la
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
}

constexpr uint64_t kTerrainVs[2] = {0x82424A2736C4DA97ull, 0x186034317690467Aull};
constexpr uint64_t kCompositorPs = 0x24B2D8392DE1D3F6ull, kTrailPs = 0xC48E117B47295D75ull;
constexpr uint64_t kFlareVsCode = 0xADF9AFC4C10921B9ull;  // huella del microcódigo, ya parcheado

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
  if (h.valid && h.image && h.closed && h.front == front && h.scene_w == width && h.scene_h == height) {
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
  h.valid = h.closed = false;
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
    m = {vs->hash, false};
    // Tabla de constantes del contenedor (D3DXSHADER_CONSTANTTABLE).
    const uint32_t header = r.state[kStateVertexShader] + native::kVsHeader, at = G32(header + 16);
    if (at && at < 0x10000) {
      const uint32_t table = header + at + 4, count = G32(table + 12), info = G32(table + 16);
      uint32_t covered = 0;
      for (uint32_t i = 0; i < std::min(count, 256u) && info < 0x10000; ++i) {
        const uint32_t set_index = G32(table + info + i * 20 + 4), n = G32(table + info + i * 20 + 8) >> 16;
        if ((set_index >> 16) != 2) continue;
        for (uint32_t k = 0; k < 4; ++k)
          if (218 + k >= (set_index & 0xFFFF) && 218 + k < (set_index & 0xFFFF) + n) covered |= 1u << k;
      }
      m.second = covered == 15;
    }
  }
  if (!m.second || r.fsr.draws.size() >= 4096) return;
  std::array<float, 16> rows;
  std::memcpy(rows.data(), &r.consts[218 * 4], sizeof(rows));
  const uint64_t key = vs->hash ^ (uint64_t(r.state[kStateIndexAddress] + c.c * 2) * 0x9E3779B97F4A7C15ull) ^
                       (uint64_t(c.b) << 37) ^ (uint64_t(c.a) << 21);
  r.fsr.draws.emplace_back(key, rows);
  if (r.ids.keys && r.ids.keys->count(key)) {
    r.ids.draw = true;
    r.ids.draw_key = key;
    r.ids.draw_matrix = rows;
  }
}

constexpr uint64_t kEyeAdaptPs = 0x3BB77DFC9EF51EABull;  // luminancia adaptada: lerp(anterior, actual, k)
// Arreglos del juego que el motor D3D12 hace en el procesador de órdenes: cambian la instantánea.
void ApplyGameFixes(Renderer& r, Cmd& c) {
  r.terrain_hd = r.trail_mask = false;
  r.ids.draw = false;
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
                  "textura desde ellos",
                  r.resolve_copies / f, r.resolve_depth / f, r.resolve_skipped_depth / f, r.resolve_bad_dest / f,
                  r.resolved.size(), r.tex_from_resolve / f) +
      fmt::format(" (primitivas sin hacer: 1 puntos {:.1f}, 8 rectángulos {:.1f}, otras {:.1f})",
                  r.skipped_prims[1] / f, r.skipped_prims[8] / f,
                  (r.draws_skipped_prim - r.skipped_prims[1] - r.skipped_prims[8]) / f);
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
          PrepareFsr(r, it->first, it->second.width, it->second.height);
          plume::RenderTexture* gamma = ApplyGamma(r, it->second);
          r.present_copied = present::Copy(r.device.get(), &r.List(), gamma ? gamma : it->second.texture.get(),
                                           it->second.width, it->second.height,
                                           it->second.format == F::R10G10B10A2_UNORM, &r.fsr, gamma != nullptr);
        }
      }
    }
    if (!r.recording) BeginFrame(r);  // también los cuadros sin órdenes cuentan
    EndFrame(r);
    r.fsr.draws.clear();
    r.fsr.objects.clear();
    r.ids.used = false;
    r.ids.pending.clear();
    r.hud.pending.clear();
    r.ids.draws = 0;
    r.ids.numbers.clear();
    r.hud.image = nullptr;
    r.hud.valid = r.hud.closed = false;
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
      "cuadro; {} registros descartados; PM4: {:.0f} constantes por cuadro, {} saltos",
      r.frames / secs, r.images.size(), double(r.image_bytes) / (1024.0 * 1024.0),
      double(g_draws.exchange(0)) / f, r.binds / f, r.color_clears / f, r.depth_clears / f,
      r.rect_clears / f, r.resolves / f, r.resolve_clears / f, r.copies / f, r.copies_saved / f,
      r.gpu_samples ? r.gpu_ms_sum / double(r.gpu_samples) : 0.0, r.gpu_ms_max,
      r.busy_us / f / 1000.0, g_dropped.load(), double(g_pm4_consts.exchange(0)) / f, g_pm4_misses.exchange(0));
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
  for (auto it = r.textures.begin(); it != r.textures.end();) {
    if (it->second.used_frame + 600 < r.frame_number) {
      if (it->second.texture)
        r.retired_textures.push_back({std::move(it->second.texture), std::move(it->second.view),
                                      it->second.descriptor, it->second.dim, r.frame_number});
      it = r.textures.erase(it);
    } else {
      ++it;
    }
  }
  for (auto it = r.vertex_buffers.begin(); it != r.vertex_buffers.end();) {
    if (it->second.used_frame + 600 < r.frame_number) {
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
    const auto t0 = std::chrono::steady_clock::now();
    // Lotes lentos (tirones): qué orden los retuvo y qué se creó.
    const uint64_t tex0 = g_r->tex_created, up0 = g_r->tex_uploaded_bytes, pipe0 = g_r->pipelines_created,
                   pus0 = g_r->pipeline_us;
    int64_t tus0[6];
    std::copy(std::begin(g_r->tex_us), std::end(g_r->tex_us), tus0);
    const int64_t wait0 = g_r->wait_us, ret0 = g_r->retire_us;
    int64_t worst_us = 0, worst_at = 0;
    CmdType worst = CmdType::kSwap;
    auto before = t0;
    for (const Cmd& c : local) {
      Process(*g_r, c, local_payload.data());
      ++g_processed;
      const auto after = std::chrono::steady_clock::now();
      const int64_t us = std::chrono::duration_cast<std::chrono::microseconds>(after - before).count();
      before = after;
      if (us > worst_us) worst_us = us, worst = c.type, worst_at = &c - local.data();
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
                  "copia {:.1f}, creación {:.1f}", (g_r->tex_us[0] - tus0[0]) / 1000.0, (g_r->tex_us[1] - tus0[1]) / 1000.0,
                  (g_r->tex_us[2] - tus0[2]) / 1000.0, (g_r->tex_us[3] - tus0[3]) / 1000.0,
                  (g_r->tex_us[4] - tus0[4]) / 1000.0, (g_r->tex_us[5] - tus0[5]) / 1000.0);
    }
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

std::unique_ptr<Renderer> CreateRenderer();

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
    if (ok) {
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

}  // namespace

void Initialize(rex::graphics::GraphicsSystem*, rex::memory::Memory* memory) {
  ProbeBase();
  g_memory = memory;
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
  shaders::Start();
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
  g_r = r.release();
  g_stop = false;
  g_thread = std::thread(ThreadMain);
  g_presenting = mode != "sombra";
  g_replaces = mode == "todo";
  rex::graphics::ac6_wait_recorded = &WaitRecorded;
  rex::graphics::ac6_replaces_gpu = &ReplacesGpu;
  g_active.store(true, std::memory_order_release);
}

void Shutdown() {
  if (!g_active.exchange(false)) return;
  {
    std::lock_guard lock(g_queue_mutex);
    g_stop = true;
  }
  g_queue_cv.notify_one();
  if (g_thread.joinable()) g_thread.join();
  if (g_cap_writer.joinable()) g_cap_writer.join();
  shaders::Stop();
  if (g_r->recording) g_r->List().end();
  StopPipelineStore();
  SavePipelineCache(g_r->device.get(), true);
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
  if (last != Clock::time_point{} && us > 50000 && us < 2000000)
    REXLOG_WARN("AC6 VK cuadro lento: {:.1f} ms entre Swaps; el hilo de render del juego usó {:.1f} ms de CPU y esperó "
                "{:.1f} ms a la grabación; la grabación esperó {:.1f} ms a la GPU; proceso {:.1f} ms de CPU; {} órdenes en cola; disco: {} lecturas ({} KB), {} escrituras ({} KB), {} otras", us / 1000.0,
                (cpu - last_cpu) / 1000.0, waited / 1000.0, gpu_waited / 1000.0, (proc - last_proc) / 1000.0,
                g_pushed.load() - g_processed.load(), io.ReadOperationCount - last_io.ReadOperationCount,
                (io.ReadTransferCount - last_io.ReadTransferCount) >> 10, io.WriteOperationCount - last_io.WriteOperationCount,
                (io.WriteTransferCount - last_io.WriteTransferCount) >> 10, io.OtherOperationCount - last_io.OtherOperationCount);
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

}  // namespace ac6::vk
