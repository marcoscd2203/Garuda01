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
#include "ac6_vk_shaders.h"

#include "../ac6_autotest.h"
#include "../ac6_native_state.h"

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

REXCVAR_DECLARE(std::string, ac6_screenshot_dir);
REXCVAR_DEFINE_DOUBLE(ac6_vk_dump_seconds, 0.0, "AC6/Vulkan",
                      "Paso 17: cada cuántos segundos se vuelca a BMP la imagen del renderer propio "
                      "(junto a las capturas de ac6_screenshot_dir, como vk-t*.bmp; 0 = no)");
REXCVAR_DEFINE_BOOL(ac6_vk_draws, true, "AC6/Vulkan",
                    "Paso 14: graba los draws del juego en el renderer propio");
REXCVAR_DEFINE_STRING(ac6_vk_renderer, "off", "AC6/Vulkan",
                      "Renderer Vulkan propio: off | sombra (V1: superficies y borrados reales en "
                      "una cola aparte, sin presentar)");
REXCVAR_DEFINE_DOUBLE(ac6_vk_scale, 1.0, "AC6/Vulkan",
                      "Escala de las superficies del renderer propio (1.5 = 1080p nativo)");
REXCVAR_DEFINE_STRING(ac6_vk_capture, "", "AC6/Vulkan",
                      "Archivo de captura del renderer propio (vacío = sin captura; requiere modo sombra)");
REXCVAR_DEFINE_DOUBLE(ac6_vk_capture_start, 60.0, "AC6/Vulkan",
                      "Segundos desde el arranque del renderer propio hasta que empieza la captura");
REXCVAR_DEFINE_INT32(ac6_vk_capture_frames, 3, "AC6/Vulkan", "Cuadros que graba la captura");
REXCVAR_DEFINE_BOOL(ac6_vk_capture_memory, true, "AC6/Vulkan",
                    "La captura incluye la memoria física del invitado (512 MB)");
REXCVAR_DEFINE_STRING(ac6_vk_replay, "", "AC6/Vulkan",
                      "Reproduce esta captura sin arrancar el juego, escribe <captura>.informe.txt y sale");
REXCVAR_DEFINE_INT32(ac6_vk_replay_loops, 1, "AC6/Vulkan",
                     "Veces que se reproduce la captura (para medir tiempos)");

namespace plume {
std::unique_ptr<RenderInterface> CreateVulkanInterface();
}

namespace ac6::vk {
namespace {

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
  uint32_t float_color = 0;
  // Paso 9 (kDraw): posición de la instantánea en el payload del lote y de las constantes ALU
  // si cambiaron desde el draw anterior (kNoPayload si no).
  uint32_t payload = kNoPayload, const_payload = kNoPayload;
};

static_assert(std::is_trivially_copyable_v<Cmd>);

// Formato de captura (.ac6vk): cabecera, memoria física (si la hay) y los Cmd tal cual.
struct CaptureHeader {
  char magic[8] = {'A', 'C', '6', 'V', 'K', 'C', 'A', 'P'};
  uint32_t version = 5;  // 2: tipos del paso 7; 3: colores de borrado (paso 8); 4: estado (paso 9);
                         // 5: bool y loop en la instantánea (paso 11)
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
std::vector<Cmd> g_queue;
std::vector<uint32_t> g_payload;  // paso 9: instantáneas de los Cmd de g_queue (mismo lote)
bool g_stop = false;
std::atomic<bool> g_active{false};
std::atomic<uint64_t> g_draws{0}, g_dropped{0};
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
};
CaptureState g_cap;
rex::memory::Memory* g_memory = nullptr;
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
      return;
    }
    Cmd k = c;
    if (state) k.payload = AppendPayload(g_payload, state, state_words);
    if (consts) k.const_payload = AppendPayload(g_payload, consts, const_words);
    g_queue.push_back(k);
  }
  if (c.type == CmdType::kFrame || c.type == CmdType::kSwap) g_queue_cv.notify_one();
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
};

struct FrameSlot {
  std::unique_ptr<plume::RenderCommandList> list;
  std::unique_ptr<plume::RenderCommandFence> fence;
  std::unique_ptr<plume::RenderQueryPool> queries;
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
};

// Paso 11: bloques por draw. VS c0-c255 (4096 B), PS c0-c223 (3584 B; XenosRecomp no pasa de
// 224) y compartidas (1024 B: índices de textura y sampler por ranura, y desde +512 g_Booleans,
// g_SwappedTexcoords, g_HalfPixelOffset y g_AlphaThreshold; ver shader_common.h).
constexpr uint32_t kConstRing = 16u << 20, kConstAlign = 256;
constexpr uint32_t kVsConstBytes = 256 * 16, kPsConstBytes = 224 * 16, kSharedBytes = 1024;
struct DrawConstants {
  uint64_t vs = 0, ps = 0, shared = 0;  // direcciones de dispositivo (las constantes push)
};

// Paso 12: búfer de vértices del juego ya con los bytes en el orden del PC. Se guarda entre
// cuadros por (dirección, tamaño) y se comprueba su contenido con XXH3 una vez por cuadro.
struct VertexBuffer {
  std::unique_ptr<plume::RenderBuffer> buffer;
  uint64_t hash = 0, checked_frame = ~0ull, used_frame = 0;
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
  bool streaming = false;  // varios comienzos en un cuadro: se copia solo lo que usa cada draw
};
// Búferes viejos que aún puede leer la GPU: se sueltan cuando su cuadro ha salido.
struct RetiredBuffer {
  std::unique_ptr<plume::RenderBuffer> buffer;
  uint64_t frame;
};
// Descripción de vértices del draw actual (la usará el paso 14).
struct VertexBinding {
  plume::RenderBuffer* buffer;
  uint32_t stride;  // bytes
  uint64_t offset = 0;
  uint32_t size = 0;
};
// Trozo de vértices listo para enlazar.
struct VertexSlice {
  plume::RenderBuffer* buffer = nullptr;
  uint64_t offset = 0;
  uint32_t size = 0;
};
struct VertexAttribute {
  uint32_t location, binding, offset;  // offset en bytes
  plume::RenderFormat format;
};
constexpr uint32_t kIndexRing = 32u << 20;
constexpr uint32_t kVertexRing = 64u << 20;     // vértices dinámicos por cuadro
constexpr uint32_t kVertexRingMax = 4u << 20;   // más grandes: búfer persistente nuevo

// Paso 13: texturas del juego. Índices en 4 conjuntos de descriptores sin límite (2D, 3D, cubo y
// samplers, como espera shader_common.h); el 0 de cada uno es una textura negra de 1x1.
constexpr uint32_t kTextureDescriptors = 8192, kSamplerDescriptors = 1024, kTexDims = 3;
struct GuestTexture {
  std::unique_ptr<plume::RenderTexture> texture;
  std::unique_ptr<plume::RenderTextureView> view;
  uint32_t descriptor = 0, dim = 0;  // dim: 0 2D, 1 3D, 2 cubo
  uint64_t hash = 0, checked_frame = ~0ull, used_frame = 0;
  uint64_t sample = 0, changed_frame = 0;  // muestra rápida y último cuadro con cambios
  uint32_t base_address = 0, base_bytes = 0;
};
struct RetiredTexture {
  std::unique_ptr<plume::RenderTexture> texture;
  std::unique_ptr<plume::RenderTextureView> view;
  uint32_t descriptor, dim;
  uint64_t frame;
};

struct Renderer {
  std::unique_ptr<plume::RenderInterface> iface;
  std::unique_ptr<plume::RenderDevice> device;
  std::unique_ptr<plume::RenderCommandQueue> queue;
  plume::RenderFormat d24s8 = plume::RenderFormat::D24_UNORM_S8_UINT;
  std::array<FrameSlot, kFrameSlots> slots;
  uint32_t slot = 0;
  bool recording = false;

  std::map<SurfKey, uint32_t> index;
  std::vector<std::unique_ptr<Image>> images;
  std::array<uint32_t, kEdramTiles> owner;
  uint64_t image_bytes = 0;
  bool image_limit_logged = false;

  // Contadores de la ventana de 5 s.
  uint64_t frames = 0, binds = 0, copies = 0, copies_saved = 0, color_clears = 0,
           depth_clears = 0, rect_clears = 0, resolves = 0, resolve_clears = 0;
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
  std::array<uint32_t, kConstWords> consts{};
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
  std::unique_ptr<plume::RenderBuffer> zero_vertices;  // 64 B a cero: vfetch sin parchear (formato 0)
  uint64_t unpatched_inputs = 0;
  // Paso 13: texturas.
  std::array<std::unique_ptr<plume::RenderDescriptorSet>, kTexDims + 1> sets;  // 2D, 3D, cubo, samplers
  std::array<std::vector<uint32_t>, kTexDims> free_descriptors;
  std::array<std::unique_ptr<plume::RenderTexture>, kTexDims> dummy;
  std::array<std::unique_ptr<plume::RenderTextureView>, kTexDims> dummy_view;
  std::unordered_map<uint64_t, GuestTexture> textures;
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
  std::set<SurfKey> tiled_keys;  // claves ampliadas: no se modelan en la EDRAM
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
    uint32_t descriptor = 0, width = 0, height = 0;
    plume::RenderFormat format = plume::RenderFormat::UNKNOWN;
    uint64_t used_frame = 0;
  };
  std::unordered_map<uint32_t, Resolved> resolved;
  uint64_t resolve_copies = 0, resolve_skipped_depth = 0, resolve_bad_dest = 0, tex_from_resolve = 0;
  // Paso 17: volcado de la imagen presentada (lectura de vuelta tras salir su cuadro).
  struct Dump {
    std::unique_ptr<plume::RenderBuffer> buffer;
    uint64_t frame = 0;
    uint32_t width = 0, height = 0, row = 0;
    plume::RenderFormat format = plume::RenderFormat::UNKNOWN;
    std::string name;
  };
  std::vector<Dump> dumps;
  // Depuración: traza de un cuadro entero (superficies, draws, borrados y resolves).
  bool trace = false, trace_done = false;
  std::string trace_target;
  uint32_t trace_draws = 0, trace_skipped = 0;
  std::string trace_log;
  double last_dump = -1e9;
  std::unordered_map<uint64_t, uint32_t> sampler_index;
  std::vector<std::unique_ptr<plume::RenderSampler>> samplers;
  std::array<uint32_t, 4 * 32> draw_tex{};  // índices 2D, 3D, cubo (32 cada uno) y samplers
  std::array<uint32_t, 4 * 32> last_tex{};
  uint64_t tex_sampled = 0, tex_uploaded_bytes = 0, tex_hashed_bytes = 0, tex_created = 0, tex_bad = 0,
           tex_unsupported = 0, tex_binds = 0;
  std::vector<VertexBinding> draw_bindings;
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
  uint64_t rec_ns[6] = {};  // RecordDraw: preparación, clave+pipeline, destino, enlaces, draw, total sin dibujar
  uint64_t prof_tick = 0;
  bool lost = false;          // dispositivo perdido: no se graba nada más
  std::chrono::steady_clock::time_point last_report = std::chrono::steady_clock::now();

  plume::RenderCommandList& List() { return *slots[slot].list; }
};

Renderer* g_r = nullptr;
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

double Scale() { return std::clamp(REXCVAR_GET(ac6_vk_scale), 0.25, 8.0); }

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
void CopySurface(Renderer& r, Image& dst, Image& src) {
  const SurfKey &a = dst.key, &b = src.key;
  if (a.depth != b.depth || dst.format != src.format || a.samples != b.samples || a.pitch != b.pitch) {
    static std::set<std::string> s_logged;
    if (s_logged.size() < 16 && s_logged.insert(Describe(a) + "<-" + Describe(b)).second)
      REXLOG_WARN("AC6 VK copia entre superficies sin hacer: {} <- {}", Describe(a), Describe(b));
    ++g_surface_skipped;
    return;
  }
  const uint32_t sx = a.samples >= 2 ? 2 : 1, sy = a.samples >= 1 ? 2 : 1;
  const int32_t per_row = int32_t((a.pitch * sx * (Is64bpp(a) ? 2 : 1) + 79) / 80);
  const int32_t delta = int32_t(b.base) - int32_t(a.base);
  if (per_row <= 0 || delta % per_row) {
    ++g_surface_skipped;
    return;
  }
  // Filas de píxeles (sin escalar) de dst donde empieza src.
  const int32_t offset = delta / per_row * int32_t(16 / sy);
  const double scale = Scale();
  const int32_t y0 = std::max(0, offset), y1 = std::min<int32_t>(int32_t(a.height), offset + int32_t(b.height));
  if (y1 <= y0) return;
  const int32_t dy0 = int32_t(std::lround(y0 * scale)), dy1 = std::min<int32_t>(int32_t(dst.height), int32_t(std::lround(y1 * scale)));
  const int32_t sy0 = int32_t(std::lround((y0 - offset) * scale));
  const int32_t rows = std::min(dy1 - dy0, int32_t(src.height) - sy0);
  const int32_t width = int32_t(std::min(dst.width, src.width));
  if (rows <= 0 || width <= 0) return;
  Transition(r, src, plume::RenderTextureLayout::COPY_SOURCE);
  Transition(r, dst, plume::RenderTextureLayout::COPY_DEST);
  const plume::RenderBox box(0, sy0, width, sy0 + rows);
  r.List().copyTextureRegion(plume::RenderTextureCopyLocation::Subresource(dst.texture.get()),
                             plume::RenderTextureCopyLocation::Subresource(src.texture.get()), 0,
                             uint32_t(dy0), 0, &box);
  ++g_surface_copies;
}

// Dibujo en una superficie: si sus bloques de EDRAM los escribió otra, se trae ese contenido (una
// copia por origen, paso 16), salvo que se haya borrado antes.
void ModelWrite(Renderer& r, Image& img) {
  // La superficie del tiling a tamaño completo no cabe en la EDRAM: su contenido sale por los
  // Resolve, no por los bloques que comparte con otras.
  if (r.tiled_keys.count(img.key)) {
    img.pending_clear = false;
    return;
  }
  // Atajo: ya es dueña de todos sus bloques (lo normal entre draws seguidos a la misma superficie).
  if (img.owns_all) {
    img.pending_clear = false;
    return;
  }
  std::map<uint32_t, uint32_t> sources;
  for (uint32_t t = 0; t < img.tiles; ++t) {
    uint32_t& o = r.owner[(img.key.base + t) % kEdramTiles];
    if (o != img.index && o != ~0u) ++sources[o];
    o = img.index;
  }
  for (const auto& [o, n] : sources)
    if (o < r.images.size() && r.images[o]) r.images[o]->owns_all = false;
  img.owns_all = true;
  if (img.pending_clear) r.copies_saved += sources.size();
  else r.copies += sources.size();
  if (!img.pending_clear && r.recording)
    for (const auto& [o, n] : sources)
      if (o < r.images.size() && r.images[o]) CopySurface(r, img, *r.images[o]);
  img.pending_clear = false;
}

// Espera a que termine el envío de una ranura y anota su tiempo de GPU.
void Retire(Renderer& r, FrameSlot& s) {
  if (!s.submitted) return;
  r.queue->waitForCommandFence(s.fence.get());  // también la reinicia
  if (const int32_t error = debug::DeviceError(); error && !r.lost) {
    r.lost = true;
    REXLOG_ERROR("AC6 VK: error {} del dispositivo (¿perdido?); el renderer propio se detiene. {}",
                 error, r.crumbs.Report());
  }
  s.queries->queryResults();
  const uint64_t* ts = s.queries->getResults();  // en nanosegundos
  if (ts[1] >= ts[0]) {
    const double ms = double(ts[1] - ts[0]) * 1e-6;
    r.gpu_ms_sum += ms;
    r.gpu_ms_max = std::max(r.gpu_ms_max, ms);
    ++r.gpu_samples;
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
    words[i] = rex::memory::load_and_swap<uint32_t>(g_memory->virtual_membase() + c.a + 0x1C + 4 * i);
  rex::graphics::xenos::xe_gpu_texture_fetch_t f;
  std::memcpy(&f, words, sizeof(f));
  const auto it = r.resolved.find((uint32_t(f.base_address) << 12) & 0x1FFFFFFFu);
  if (it == r.resolved.end() || !it->second.texture) return;
  const auto& res = it->second;
  const uint32_t bpp = plume::RenderFormatSize(res.format);
  if (bpp != 4 && bpp != 8) return;
  r.last_dump = t;
  if (!r.trace_done && ac6::autotest::FlyingForCaptures() && t > 120) {
    r.trace = true;  // el cuadro siguiente
    r.trace_done = true;
    r.trace_log.clear();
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
  s.list->resetQueryPool(s.queries.get(), 0, 2);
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
  // Búferes retirados cuyo cuadro ya terminó (Retire acaba de esperar a esta ranura).
  std::erase_if(r.retired, [&](const RetiredBuffer& b) { return b.frame + kFrameSlots <= r.frame_number; });
  std::erase_if(r.dumps, [&](Renderer::Dump& d) {
    if (d.frame + kFrameSlots > r.frame_number) return false;
    WriteDump(d);
    return true;
  });
  std::erase_if(r.retired_textures, [&](RetiredTexture& t) {
    if (t.frame + kFrameSlots > r.frame_number) return false;
    if (t.descriptor) r.free_descriptors[t.dim].push_back(t.descriptor);
    return true;
  });
  r.alu_dirty = r.shared_dirty = true;  // el anillo es por cuadro: el primer draw sube todo
  r.recording = true;
}

void EndFrame(Renderer& r) {
  FrameSlot& s = r.slots[r.slot];
  s.list->setFramebuffer(nullptr);
  s.list->writeTimestamp(s.queries.get(), 1);
  r.crumbs.End(s.list.get(), r.slot);
  debug::EndLabel(s.list.get());
  s.list->end();
  const plume::RenderCommandList* lists[] = {s.list.get()};
  r.queue->executeCommandLists(lists, 1, nullptr, 0, nullptr, 0, s.fence.get());
  s.submitted = true;
  r.recording = false;
  r.slot = (r.slot + 1) % kFrameSlots;
  ++r.frames;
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
  if (c.rect_count) ++r.rect_clears;
  else img.pending_clear = true;  // un borrado parcial no evita traer el resto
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
                       (uint64_t(f.dword_5 & 3) << 18);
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
  const uint32_t aniso = uint32_t(f.aniso_filter);
  d.anisotropyEnabled = aniso >= 2 && aniso <= 5;
  d.maxAnisotropy = d.anisotropyEnabled ? (1u << (aniso - 1)) : 1;
  d.borderColor = (f.dword_5 & 3) == 0 ? plume::RenderBorderColor::TRANSPARENT_BLACK
                                       : plume::RenderBorderColor::OPAQUE_WHITE;
  auto sampler = r.device->createSampler(d);
  if (!sampler) return 0;
  const uint32_t index = uint32_t(r.samplers.size());
  r.sets[kTexDims]->setSampler(index, sampler.get());
  r.samplers.push_back(std::move(sampler));
  r.sampler_index[key] = index;
  return index;
}

// Copia el nivel base (2D o caras del cubo) de la memoria del juego a un búfer de subida, sin
// tiling y con los bytes ya intercambiados. Devuelve los bytes por fila de bloques.
bool UntileBase(const rex::graphics::xenos::xe_gpu_texture_fetch_t& f, uint32_t width, uint32_t height,
                uint32_t layers, const rex::graphics::FormatInfo& info, uint8_t* out, uint32_t& row_bytes) {
  using namespace rex::graphics;
  const uint32_t bw = (width + info.block_width - 1) / info.block_width;
  const uint32_t bh = (height + info.block_height - 1) / info.block_height;
  const uint32_t bpb = info.bytes_per_block();
  const uint32_t bpb_log2 = uint32_t(std::countr_zero(bpb));
  row_bytes = bw * bpb;
  const auto layout = texture_util::GetGuestTextureLayout(
      xenos::DataDimension(f.dimension), f.pitch, width, height, layers, f.tiled != 0, f.format,
      f.packed_mips != 0, true, 0);
  const uint8_t* base = g_memory->physical_membase() + (uint32_t(f.base_address) << 12);
  const uint32_t pitch_blocks = ((uint32_t(f.pitch) * 32) / info.block_width + 31) & ~31u;
  for (uint32_t layer = 0; layer < layers; ++layer) {
    const uint8_t* src = base + size_t(layer) * layout.base.array_slice_stride_bytes;
    uint8_t* dst = out + size_t(layer) * row_bytes * bh;
    for (uint32_t y = 0; y < bh; ++y) {
      if (f.tiled) {
        for (uint32_t x = 0; x < bw; ++x) {
          const int32_t off = texture_util::GetTiledOffset2D(int32_t(x), int32_t(y), pitch_blocks, bpb_log2);
          CopySwapped(dst + size_t(y) * row_bytes + size_t(x) * bpb, src + off, bpb, uint32_t(f.endianness));
        }
      } else {
        CopySwapped(dst + size_t(y) * row_bytes, src + size_t(y) * layout.base.row_pitch_bytes,
                    row_bytes, uint32_t(f.endianness));
      }
    }
  }
  return true;
}

// Paso 15: Resolve de RT0 a la textura del juego `dest` (objeto D3DTexture: la constante de fetch
// está en +0x1C, tras D3DResource y MipFlush). Copia la imagen entera en la GPU.
void ResolveToTexture(Renderer& r, const Cmd& c) {
  if (!c.a || !g_memory || !r.sets[0]) return;
  if ((c.flags & 7) == 4 || !(c.mask & 1)) {  // origen: profundidad (más adelante)
    ++r.resolve_skipped_depth;
    return;
  }
  Image* src = Lookup(r, c.keys[c.flags & 3]);
  if (!src) src = Lookup(r, c.keys[0]);
  if (!src) return;
  const uint8_t* vbase = g_memory->virtual_membase();
  uint32_t words[6];
  for (uint32_t i = 0; i < 6; ++i) words[i] = rex::memory::load_and_swap<uint32_t>(vbase + c.a + 0x1C + 4 * i);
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
  auto& d = r.resolved[base];
  d.used_frame = r.frame_number;
  if (!d.texture || d.width != src->width || d.height != src->height || d.format != src->format) {
    if (d.texture) {
      r.retired_textures.push_back({std::move(d.texture), std::move(d.view), d.descriptor, 0, r.frame_number});
      d.descriptor = 0;
    }
    if (r.free_descriptors[0].empty()) return;
    d.texture = r.device->createTexture(plume::RenderTextureDesc::Texture2D(src->width, src->height, 1, src->format));
    if (!d.texture) return;
    d.view = d.texture->createTextureView(plume::RenderTextureViewDesc::Texture2D(src->format));
    d.width = src->width;
    d.height = src->height;
    d.format = src->format;
    d.descriptor = r.free_descriptors[0].back();
    r.free_descriptors[0].pop_back();
    r.sets[0]->setTexture(d.descriptor, d.texture.get(), plume::RenderTextureLayout::SHADER_READ, d.view.get());
  }
  plume::RenderCommandList& list = r.List();
  const bool msaa = src->key.samples != 0;
  Transition(r, *src, msaa ? plume::RenderTextureLayout::RESOLVE_SOURCE : plume::RenderTextureLayout::COPY_SOURCE);
  list.barriers(plume::RenderBarrierStage::COPY,
                plume::RenderTextureBarrier(d.texture.get(), msaa ? plume::RenderTextureLayout::RESOLVE_DEST
                                                                  : plume::RenderTextureLayout::COPY_DEST));
  if (msaa) list.resolveTexture(d.texture.get(), src->texture.get());
  else list.copyTexture(d.texture.get(), src->texture.get());
  list.barriers(plume::RenderBarrierStage::GRAPHICS,
                plume::RenderTextureBarrier(d.texture.get(), plume::RenderTextureLayout::SHADER_READ));
  ++r.resolve_copies;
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

// Paso 13: textura de una constante de fetch (cacheada por su descripción y comprobada con XXH3
// una vez por cuadro). Devuelve el índice de descriptor (0: textura negra).
uint32_t GetTexture(Renderer& r, const rex::graphics::xenos::xe_gpu_texture_fetch_t& f, uint32_t dim) {
  using namespace rex::graphics;
  if (f.type != xenos::FetchConstantType::kTexture) {
    ++r.tex_bad;
    return 0;
  }
  if (dim == 0) {
    const auto res = r.resolved.find((uint32_t(f.base_address) << 12) & 0x1FFFFFFFu);
    if (res != r.resolved.end() && res->second.texture) {
      res->second.used_frame = r.frame_number;
      ++r.tex_from_resolve;
      return res->second.descriptor;
    }
  }
  const auto vk_format = TextureFormatOf(uint32_t(f.format));
  const FormatInfo* info = FormatInfo::Get(uint32_t(f.format));
  if (!vk_format || !info || dim == 1 /* 3D: más adelante */) {
    static std::unordered_set<uint32_t> s_logged;
    if (s_logged.size() < 32 && s_logged.insert(uint32_t(f.format) | (dim << 8)).second)
      REXLOG_WARN("AC6 VK texturas: formato {} ({}) sin soportar en dimensión {}", uint32_t(f.format),
                  info ? info->name : "?", dim);
    ++r.tex_unsupported;
    return 0;
  }
  const bool cube = dim == 2;
  const uint32_t width = f.size_2d.width + 1, height = f.size_2d.height + 1;
  const uint32_t layers = cube ? 6 : 1;
  const uint32_t bw = (width + info->block_width - 1) / info->block_width;
  const uint32_t bh = (height + info->block_height - 1) / info->block_height;
  const uint64_t bytes = uint64_t(bw) * bh * info->bytes_per_block() * layers;
  const uint32_t base_size =
      texture_util::GetGuestTextureLayout(xenos::DataDimension(f.dimension), f.pitch, width, height, layers,
                                          f.tiled != 0, f.format, f.packed_mips != 0, true, 0)
          .base.level_data_extent_bytes;
  const uint32_t base_address = uint32_t(f.base_address) << 12;
  if (!f.base_address || !bytes || bytes > (64u << 20) ||
      uint64_t(base_address) + base_size > kPhysicalMemorySize) {
    ++r.tex_bad;
    return 0;
  }
  // Clave: dirección, formato, tamaño, pitch/tiling, swizzle y dimensión (no el sampler).
  const uint32_t key_words[5] = {f.dword_0 & 0xFFC00000u, f.dword_1, f.dword_2, (f.dword_3 >> 1) & 0xFFF,
                                 (f.dword_5 & 0xE00u) | dim};
  const uint64_t key = XXH3_64bits(key_words, sizeof(key_words));
  GuestTexture& t = r.textures[key];
  t.used_frame = r.frame_number;
  if (t.texture && t.checked_frame == r.frame_number) return t.descriptor;
  const uint8_t* guest = g_memory->physical_membase() + base_address;
  t.checked_frame = r.frame_number;
  // Las texturas estables (sin cambios en 60 cuadros) solo se comprueban enteras uno de cada 8
  // cuadros, escalonadas por su clave; en los demás, una muestra de 3 trozos de 1 KB (principio,
  // centro y final). Si la muestra cambia, se comprueba entera en el acto.
  const uint64_t sample = SampleHash(guest, base_size);
  const bool stable = t.texture && r.frame_number - t.changed_frame > 60;
  if (stable && ((key ^ r.frame_number) & 7) != 0 && sample == t.sample) {
    ++r.tex_sampled;
    return t.descriptor;
  }
  const uint64_t hash = XXH3_64bits(guest, base_size);
  r.tex_hashed_bytes += base_size;
  t.sample = sample;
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
  // Datos a un búfer de subida temporal (se retira con el cuadro).
  auto staging = r.device->createBuffer(plume::RenderBufferDesc::UploadBuffer(bytes));
  uint8_t* map = staging ? static_cast<uint8_t*>(staging->map()) : nullptr;
  if (!map) {
    ++r.tex_bad;
    return 0;
  }
  uint32_t row_bytes = 0;
  UntileBase(f, width, height, layers, *info, map, row_bytes);
  staging->unmap();
  auto desc = plume::RenderTextureDesc::Texture2D(width, height, 1, *vk_format);
  desc.arraySize = layers;
  if (cube) desc.flags = plume::RenderTextureFlag::CUBE;
  t.texture = r.device->createTexture(desc);
  if (!t.texture) {
    ++r.tex_bad;
    return 0;
  }
  plume::RenderTextureViewDesc vd = cube ? plume::RenderTextureViewDesc::TextureCube(*vk_format)
                                         : plume::RenderTextureViewDesc::Texture2D(*vk_format);
  const uint32_t sw = (f.dword_3 >> 1) & 0xFFF;
  vd.componentMapping = plume::RenderComponentMapping(SwizzleOf(sw), SwizzleOf(sw >> 3), SwizzleOf(sw >> 6),
                                                      SwizzleOf(sw >> 9));
  t.view = t.texture->createTextureView(vd);
  plume::RenderCommandList& list = r.List();
  list.barriers(plume::RenderBarrierStage::COPY,
                plume::RenderTextureBarrier(t.texture.get(), plume::RenderTextureLayout::COPY_DEST));
  const uint32_t layer_bytes = row_bytes * bh;
  for (uint32_t layer = 0; layer < layers; ++layer)
    list.copyTextureRegion(plume::RenderTextureCopyLocation::Subresource(t.texture.get(), 0, layer),
                           plume::RenderTextureCopyLocation::PlacedFootprint(
                               staging.get(), *vk_format, width, height, 1, bw * info->block_width,
                               uint64_t(layer) * layer_bytes));
  list.barriers(plume::RenderBarrierStage::GRAPHICS,
                plume::RenderTextureBarrier(t.texture.get(), plume::RenderTextureLayout::SHADER_READ));
  r.retired.push_back({std::move(staging), r.frame_number});
  t.dim = dim;
  t.descriptor = r.free_descriptors[dim].back();
  r.free_descriptors[dim].pop_back();
  r.sets[dim]->setTexture(t.descriptor, t.texture.get(), plume::RenderTextureLayout::SHADER_READ, t.view.get());
  t.hash = hash;
  t.base_address = base_address;
  t.base_bytes = base_size;
  r.tex_uploaded_bytes += bytes;
  ++r.tex_created;
  return t.descriptor;
}

// Paso 13: índices de textura y sampler de las ranuras que usan el VS y el PS del draw.
void PrepareTextures(Renderer& r) {
  r.draw_tex.fill(0);
  if (!r.sets[0]) return;
  for (const uint32_t object : {r.state[kStateVertexShader], r.state[kStatePixelShader]}) {
    const auto sh = shaders::FindObject(object);
    if (!sh || !sh->ok) continue;
    for (const shaders::TextureUse& u : sh->textures) {
      if (u.slot >= 32 || u.dimension == 0) continue;  // 1D: no aparece en AC6
      const uint32_t dim = u.dimension - 1;  // 2D 0, 3D 1, cubo 2
      rex::graphics::xenos::xe_gpu_texture_fetch_t f;
      std::memcpy(&f, &r.state[kStateFetch + 6 * u.slot], sizeof(f));
      r.draw_tex[dim * 32 + u.slot] = GetTexture(r, f, dim);
      r.draw_tex[3 * 32 + u.slot] = GetSampler(r, f);
      ++r.tex_binds;
    }
  }
  if (r.draw_tex != r.last_tex) r.shared_dirty = true;
}

// Paso 14: los draws se graban de verdad (se puede apagar para aislar fallos).
#define kDrawEnabled REXCVAR_GET(ac6_vk_draws)

// Paso 14: valor de un registro de contexto de la instantánea (orden del anfitrión).
uint32_t Reg(const Renderer& r, uint32_t reg) {
  uint32_t pos = 0;
  for (const native::RegBlock& b : native::kRegBlocks) {
    if (reg >= b.first && reg < b.first + b.count) return r.state[kStateRegs + pos + (reg - b.first)];
    pos += b.count;
  }
  return 0;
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

// Paso 14: graba el draw (tras los pasos 11-13). Primero lo más sencillo: RT0 y profundidad.
// Puntero válido mientras no se vacíe la caché (hasta la próxima orden kShader).
const shaders::Translated* FindShader(Renderer& r, uint32_t object) {
  if (const auto it = r.shader_cache.find(object); it != r.shader_cache.end()) return it->second.get();
  auto t = shaders::FindObject(object);
  if (!t) return nullptr;  // las aún sin traducir se vuelven a pedir
  return r.shader_cache.emplace(object, std::move(t)).first->second.get();
}

void BindIndices(Renderer& r, plume::RenderCommandList& list, const plume::RenderBuffer* buffer,
                 plume::RenderFormat format) {
  if (r.current_ib == buffer && r.current_ib_format == format) return;
  const plume::RenderIndexBufferView ib(buffer, kIndexRing, format);
  list.setIndexBuffer(&ib);
  r.current_ib = buffer;
  r.current_ib_format = format;
}

void RecordDraw(Renderer& r, const Cmd& c) {
  auto rt = std::chrono::steady_clock::now();
  auto rlap = [&](int i) {
    const auto n = std::chrono::steady_clock::now();
    r.rec_ns[i] += uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(n - rt).count());
    rt = n;
  };
  const uint32_t prim = c.a;
  plume::RenderPrimitiveTopology topology;
  switch (prim) {  // D3DPRIMITIVETYPE de 360
    case 2: topology = plume::RenderPrimitiveTopology::LINE_LIST; break;
    case 3: topology = plume::RenderPrimitiveTopology::LINE_STRIP; break;
    case 4: topology = plume::RenderPrimitiveTopology::TRIANGLE_LIST; break;
    case 5: topology = plume::RenderPrimitiveTopology::TRIANGLE_FAN; break;
    case 6: topology = plume::RenderPrimitiveTopology::TRIANGLE_STRIP; break;
    case 13: topology = plume::RenderPrimitiveTopology::TRIANGLE_LIST; break;  // quads: con índices
    default:
      ++r.draws_skipped_prim;
      if (prim < r.skipped_prims.size()) ++r.skipped_prims[prim];
      return;  // puntos y rectángulos: más adelante
  }
  // Lista de quads: índices de 32 bits de dos triángulos por quad en el anillo del cuadro.
  uint32_t quad_index_offset = 0, quad_index_count = 0;
  if (prim == 13) {
    FrameSlot& fs = r.slots[r.slot];
    const uint32_t quads = c.b / 4;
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
      const uint32_t b = q * 4;
      const uint32_t v[6] = {index(b), index(b + 1), index(b + 2), index(b), index(b + 2), index(b + 3)};
      std::memcpy(out + q * 6, v, sizeof(v));
    }
    fs.indices_used = at + quads * 24;
    quad_index_offset = at;
    quad_index_count = quads * 6;
  }
  const uint32_t vte = Reg(r, 0x2206);  // PA_CL_VTE_CNTL
  if ((vte & 0x3F) != 0x3F) {
    ++r.draws_skipped_screen;  // coordenadas de pantalla: hace falta otra transformación
    return;
  }
  const auto vs = FindShader(r, r.state[kStateVertexShader]);
  const auto ps = FindShader(r, r.state[kStatePixelShader]);
  if (!vs || !vs->ok || !ps || !ps->ok) {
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
  if (depth && !(depth_control & 0x7)) depth = nullptr;  // ni stencil ni Z
  const uint32_t color_mask = Reg(r, 0x2104) & 0xF;
  if (color && !color_mask && depth) color = nullptr;

  rlap(0);
  // Clave del pipeline.
  const uint32_t blend = Reg(r, 0x2201), color_control = Reg(r, 0x2202), mode = Reg(r, 0x2205);
  const bool alpha_test = (color_control & 8) && ((color_control & 7) == 4 || (color_control & 7) == 6);
  uint32_t spec = 0;
  for (const auto& in : vs->inputs)
    if ((in.usage == 3 || in.usage == 6 || in.usage == 7) && (in.format == 16 || in.format == 17)) spec |= 1;
  if (alpha_test) spec |= 2;
  spec &= vs->spec_constants_mask | ps->spec_constants_mask;
  uint64_t key_words[24] = {vs->hash, ps->hash, uint64_t(prim), blend, color_control & 0x10,
                            (mode & 0x7) | (uint64_t((color ? color : depth)->key.samples) << 8),
                            color ? uint64_t(color->format) : 0,
                            depth ? uint64_t(depth->format) : 0,
                            depth ? depth_control | ((depth_control & 1) ? uint64_t(Reg(r, 0x210D) & 0xFFFFFF) << 32 : 0) : 0,
                            color_mask, spec, r.draw_attributes.size()};
  uint32_t n = 12;
  for (const VertexAttribute& a : r.draw_attributes)
    if (n < 24) key_words[n++] = (uint64_t(a.location) << 48) | (uint64_t(a.binding) << 40) |
                                 (uint64_t(a.offset) << 16) | uint64_t(a.format);
  uint64_t strides = 0;
  for (const VertexBinding& b : r.draw_bindings) strides = strides * 1315423911ull + b.stride;
  const uint64_t key = XXH3_64bits(key_words, n * 8) ^ (strides * 0x9E3779B97F4A7C15ull);
  auto& pipeline = r.pipelines[key];
  if (!pipeline) {
    const auto t0 = std::chrono::steady_clock::now();
    plume::RenderShader* vsm = GetModule(r, *vs);
    plume::RenderShader* psm = GetModule(r, *ps);
    if (!vsm || !psm) {
      ++r.draws_no_pipeline;
      return;
    }
    std::vector<plume::RenderInputSlot> slots;
    for (uint32_t i = 0; i < r.draw_bindings.size(); ++i) slots.emplace_back(i, r.draw_bindings[i].stride);
    std::vector<plume::RenderInputElement> elements;
    for (const VertexAttribute& a : r.draw_attributes)
      elements.emplace_back("TEXCOORD", a.location, a.location, a.format, a.binding, a.offset);
    plume::RenderGraphicsPipelineDesc d;
    d.pipelineLayout = r.layout.get();
    d.vertexShader = vsm;
    d.pixelShader = psm;
    d.primitiveTopology = topology;
    // PA_SU_SC_MODE_CNTL: bit 0 descarta las caras delanteras, bit 1 las traseras; bit 2: las
    // delanteras van en el sentido de las agujas del reloj.
    d.cullMode = (mode & 3) == 1 ? plume::RenderCullMode::FRONT
               : (mode & 3) == 2 ? plume::RenderCullMode::BACK
                                 : plume::RenderCullMode::NONE;
    d.frontFace = (mode & 4) ? plume::RenderFrontFace::CLOCKWISE : plume::RenderFrontFace::COUNTER_CLOCKWISE;
    d.depthClipEnabled = true;
    d.multisampling = plume::RenderMultisampling(plume::RenderSampleCounts(1u << (color ? color : depth)->key.samples));
    if (color) {
      d.renderTargetCount = 1;
      d.renderTargetFormat[0] = color->format;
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
      d.depthTargetFormat = depth->format;
      d.depthEnabled = (depth_control & 2) != 0;
      d.depthWriteEnabled = (depth_control & 4) != 0;
      d.depthFunction = CompareOf(depth_control >> 4);
      d.stencilEnabled = (depth_control & 1) != 0;
      const uint32_t ref_mask = Reg(r, 0x210D);  // RB_STENCILREFMASK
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
    d.inputSlots = slots.data();
    d.inputSlotsCount = uint32_t(slots.size());
    d.inputElements = elements.data();
    d.inputElementsCount = uint32_t(elements.size());
    const plume::RenderSpecConstant sc(0, spec);
    d.specConstants = &sc;
    d.specConstantsCount = 1;
    pipeline = r.device->createGraphicsPipeline(d);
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
  const std::array<float, 6> vp = {(xo - xs) * k, (yo + ys) * k, 2 * xs * k, -2 * ys * k,
                                   std::clamp(zo, 0.0f, 1.0f), std::clamp(zo + zs, 0.0f, 1.0f)};
  if (vp != r.current_viewport) {
    list.setViewports(plume::RenderViewport(vp[0], vp[1], vp[2], vp[3], vp[4], vp[5]));
    r.current_viewport = vp;
  }
  const uint32_t tl = Reg(r, 0x2081), br = Reg(r, 0x2082);
  auto sc = [&](uint32_t v, uint32_t limit) {
    return std::clamp<int32_t>(int32_t(std::lround(v * scale)), 0, int32_t(limit));
  };
  const std::array<int32_t, 4> sr = {sc(tl & 0x7FFF, target.width), sc((tl >> 16) & 0x7FFF, target.height),
                                     sc(br & 0x7FFF, target.width), sc((br >> 16) & 0x7FFF, target.height)};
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
  std::array<plume::RenderVertexBufferView, 16> views;
  std::array<plume::RenderInputSlot, 16> slots;
  const uint32_t nb = std::min<uint32_t>(uint32_t(r.draw_bindings.size()), 16);
  for (uint32_t i = 0; i < nb; ++i) {
    const VertexBinding& b = r.draw_bindings[i];
    views[i] = plume::RenderVertexBufferView(plume::RenderBufferReference(b.buffer, b.offset), b.size);
    slots[i] = plume::RenderInputSlot(i, b.stride);
  }
  if (nb) list.setVertexBuffers(0, views.data(), nb, slots.data());
  rlap(3);
  if (quad_index_count) {
    FrameSlot& fs = r.slots[r.slot];
    BindIndices(r, list, fs.indices.get(), plume::RenderFormat::R32_UINT);
    list.drawIndexedInstanced(quad_index_count, 1, quad_index_offset / 4, 0, 0);
  } else if (c.flags) {
    FrameSlot& fs = r.slots[r.slot];
    BindIndices(r, list, fs.indices.get(),
                r.draw_index_32 ? plume::RenderFormat::R32_UINT : plume::RenderFormat::R16_UINT);
    list.drawIndexedInstanced(c.b, 1, r.draw_index_offset / (r.draw_index_32 ? 4 : 2), 0, 0);
  } else {
    list.drawInstanced(c.b, 1, c.c, 0);
  }
  rlap(4);
  ++r.draws_done;
}

// Paso 12: formato de Vulkan de un formato de vértice de Xenos (tras intercambiar bytes por
// palabras de 32 bits). Las entradas uint4 del shader leen la palabra tal cual.
std::optional<plume::RenderFormat> VertexFormatOf(const shaders::VertexInput& in) {
  using F = plume::RenderFormat;
  const bool n = in.is_normalized, sg = in.is_signed;
  if (in.is_uint) {
    switch (in.format) {
      case 6: case 7: case 16: case 17: case 25: case 33: case 36: return F::R32_UINT;
      case 26: case 32: case 34: case 37: return F::R32G32_UINT;
      case 31: return F::R32_UINT;
      case 35: case 38: return F::R32G32B32A32_UINT;
      case 57: return F::R32G32B32_UINT;
      default: return std::nullopt;
    }
  }
  switch (in.format) {
    case 6:
      return n ? (sg ? F::R8G8B8A8_SNORM : F::R8G8B8A8_UNORM) : (sg ? F::R8G8B8A8_SSCALED : F::R8G8B8A8_USCALED);
    case 7: return F::R10G10B10A2_UNORM;
    case 25:
      return n ? (sg ? F::R16G16_SNORM : F::R16G16_UNORM) : (sg ? F::R16G16_SSCALED : F::R16G16_USCALED);
    case 26:
      return n ? (sg ? F::R16G16B16A16_SNORM : F::R16G16B16A16_UNORM)
               : (sg ? F::R16G16B16A16_SSCALED : F::R16G16B16A16_USCALED);
    case 31: return F::R16G16_FLOAT;
    case 32: return F::R16G16B16A16_FLOAT;
    case 33: return sg ? F::R32_SINT : F::R32_UINT;
    case 34: return sg ? F::R32G32_SINT : F::R32G32_UINT;
    case 35: return sg ? F::R32G32B32A32_SINT : F::R32G32B32A32_UINT;
    case 36: return F::R32_FLOAT;
    case 37: return F::R32G32_FLOAT;
    case 38: return F::R32G32B32A32_FLOAT;
    case 57: return F::R32G32B32_FLOAT;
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
                            const std::function<uint32_t()>& used_fn) {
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
    if (vb.starts_in_frame >= 3) vb.streaming = true;
  }
  const bool grew = vb.buffer && address < vb.base;
  if (!vb.buffer || grew) vb.base = vb.buffer ? std::min(vb.base, address) : address;
  const uint32_t region = end - vb.base;
  const uint32_t offset = address - vb.base;
  const uint8_t* guest = pbase + vb.base;

  // Búfer que se rellena durante el cuadro: copia entera al anillo la primera vez del cuadro y,
  // en cada draw, solo los bytes que lee (el juego los acaba de escribir).
  if (vb.streaming && region <= kVertexRingMax) {
    FrameSlot& fs = r.slots[r.slot];
    if (vb.ring_frame != r.frame_number || vb.ring_hash != vb.base) {
      const uint32_t at = RingVertices(r, guest, region, endian);
      if (at != ~0u) {
        vb.ring_frame = r.frame_number;
        vb.ring_hash = vb.base;  // la copia empieza en esta base
        vb.ring_offset = at;
        auto& top = r.ring_by_key[key];
        top.first += region;
        ++top.second;
      }
    } else {
      const uint32_t used = used_fn();
      const uint32_t n = used ? std::min(used, size) : size;
      CopySwapped(fs.vertices_map + vb.ring_offset + offset, pbase + address, n, endian);
      r.vb_ring_bytes += n;
    }
    if (vb.ring_frame == r.frame_number)
      return {fs.vertices.get(), uint64_t(vb.ring_offset) + offset, size};
  }

  // Estático o poco cambiante: búfer persistente comprobado con XXH3 (los pequeños en cada uso;
  // los grandes, una vez por cuadro).
  if (vb.buffer && !grew && vb.checked_frame == r.frame_number && region > (64u << 10))
    return {vb.buffer.get(), offset, size};
  const auto t0 = std::chrono::steady_clock::now();
  const uint64_t hash = XXH3_64bits(guest, region);
  r.vb_hash_us += uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(
                               std::chrono::steady_clock::now() - t0).count());
  r.vb_hashed_bytes += region;
  vb.checked_frame = r.frame_number;
  if (vb.buffer && !grew && vb.hash == hash) return {vb.buffer.get(), offset, size};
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
  vb.buffer = r.device->createBuffer(plume::RenderBufferDesc::UploadBuffer(region, plume::RenderBufferFlag::VERTEX));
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

// Vértices que lee un draw (máximo índice + 1, o inicio + cuenta sin índices); 0 si no se sabe.
uint32_t NeededVertices(Renderer& r, const Cmd& c) {
  if (!c.flags) return c.c + c.b;
  const uint32_t object = r.state[kStateIndexBuffer];
  const uint32_t address = r.state[kStateIndexAddress];
  if (!object || !address) return 0;
  const bool i32 = (rex::memory::load_and_swap<uint32_t>(g_memory->virtual_membase() + object) >> 31) != 0;
  const uint32_t isize = i32 ? 4 : 2;
  const uint64_t first = uint64_t(address) + uint64_t(c.c) * isize, bytes = uint64_t(c.b) * isize;
  if (first + bytes > kPhysicalMemorySize) return 0;
  const uint8_t* p = g_memory->physical_membase() + first;
  uint32_t top = 0;
  if (i32) {
    for (uint32_t i = 0; i < c.b; ++i) {
      const uint32_t v = rex::memory::load_and_swap<uint32_t>(p + 4 * i) & 0x00FFFFFFu;
      if (v != 0x00FFFFFFu) top = std::max(top, v);
    }
  } else {
    for (uint32_t i = 0; i < c.b; ++i) {
      const uint16_t v = rex::memory::load_and_swap<uint16_t>(p + 2 * i);
      if (v != 0xFFFF) top = std::max<uint32_t>(top, v);
    }
  }
  return top + 1;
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
  const uint8_t* vbase = g_memory->virtual_membase();
  const uint32_t object = r.state[kStateVertexShader];
  // Como XenosRecomp: el programa empieza en physicalOffset (primera palabra de la tabla Shader
  // del contenedor, cuyo offset está en +24 de la cabecera).
  const uint32_t header = object + native::kVsHeader;
  const uint32_t shader_table = header + rex::memory::load_and_swap<uint32_t>(vbase + header + 24);
  const uint32_t code_offset = rex::memory::load_and_swap<uint32_t>(vbase + shader_table);
  const uint32_t code =
      rex::memory::load_and_swap<uint32_t>(vbase + object + native::kVsLiteralBase) + code_offset;
  const uint32_t physical_size = rex::memory::load_and_swap<uint32_t>(vbase + header + 8);
  const uint32_t code_size = physical_size > code_offset ? physical_size - code_offset : 0;
  auto word = [&](uint32_t instr, uint32_t w) {
    return rex::memory::load_and_swap<uint32_t>(vbase + code + instr * 12 + w * 4);
  };
  std::array<int32_t, 96> slot_binding;
  slot_binding.fill(-1);
  int64_t needed_cache = -1;  // NeededVertices, calculado una sola vez y solo si hace falta
  auto needed = [&]() -> uint32_t {
    if (needed_cache < 0) needed_cache = NeededVertices(r, c);
    return uint32_t(needed_cache);
  };
  int32_t zero_binding = -1;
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
      if (!r.zero_vertices) {
        r.zero_vertices = r.device->createBuffer(
            plume::RenderBufferDesc::UploadBuffer(64, plume::RenderBufferFlag::VERTEX));
        if (r.zero_vertices) {
          if (void* z = r.zero_vertices->map()) {
            std::memset(z, 0, 64);
            r.zero_vertices->unmap();
          }
        }
      }
      if (!r.zero_vertices) {
        ++r.draws_bad_format;
        return;
      }
      if (zero_binding < 0) {
        zero_binding = int32_t(r.draw_bindings.size());
        r.draw_bindings.push_back({r.zero_vertices.get(), 0, 0, 64});
      }
      r.draw_attributes.push_back({in.location, uint32_t(zero_binding), 0,
                                   in.is_uint ? plume::RenderFormat::R32G32B32A32_UINT
                                              : plume::RenderFormat::R32G32B32A32_FLOAT});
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
      if ((w0 & 3) != 3 || !size || uint64_t(address) + size > kPhysicalMemorySize) {
        ++r.draws_bad_fetch;
        return;
      }
      const uint32_t stride_bytes = in.stride * 4;
      const VertexSlice slice = GetVertexBuffer(r, address, size, endian, [&]() -> uint32_t {
        const uint64_t used = uint64_t(needed()) * stride_bytes;
        return used && used < size ? uint32_t(used) : 0;
      });
      if (!slice.buffer) {
        ++r.draws_bad_fetch;
        return;
      }
      slot_binding[in.fetch_slot] = int32_t(r.draw_bindings.size());
      r.draw_bindings.push_back({slice.buffer, in.stride * 4, slice.offset, slice.size});
    }
    const auto format = VertexFormatOf(in);
    if (!format) {
      static std::unordered_set<uint32_t> s_formats;
      if (s_formats.size() < 32 && s_formats.insert(in.format | (in.is_uint << 8) | (in.usage << 16)).second)
        REXLOG_WARN("AC6 VK vértices: formato {} sin soportar (uint4 {}, uso {}, con signo {}, "
                    "normalizado {})", in.format, in.is_uint, in.usage, in.is_signed, in.is_normalized);
      ++r.draws_bad_format;
      return;
    }
    r.draw_attributes.push_back({in.location, uint32_t(slot_binding[in.fetch_slot]), in.offset * 4, *format});
  }
  if (c.flags) {
    const uint32_t object = r.state[kStateIndexBuffer];
    const uint32_t address = r.state[kStateIndexAddress];
    if (!object || !address) {
      ++r.draws_bad_fetch;
      return;
    }
    r.draw_index_32 = (rex::memory::load_and_swap<uint32_t>(g_memory->virtual_membase() + object) >> 31) != 0;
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
    s.indices_used = at + uint32_t(bytes);
    r.draw_index_offset = at;
    r.ib_bytes += bytes;
  }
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
      // +516 g_SwappedTexcoords, +520 g_HalfPixelOffset, +528 g_AlphaThreshold: pasos 13-14.
      r.draw_consts.shared = a;
      ++r.shared_uploads;
    }
    r.shared_dirty = false;
  }
}

// Paso 9: toma la instantánea del draw. Más adelante (pasos 10-14) aquí se graba el draw.
void ProcessDraw(Renderer& r, const Cmd& c, const uint32_t* payload) {
  ++r.state_draws;
  r.draw_primitives += c.b;
  if (c.flags) ++r.indexed_draws;
  if (c.payload == kNoPayload || !payload) return;
  using PClock = std::chrono::steady_clock;
  auto pt = PClock::now();
  auto lap = [&](int i) {
    const auto n = PClock::now();
    r.prof_us[i] += uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(n - pt).count());
    pt = n;
  };
  const uint32_t* s = payload + c.payload;
  for (uint32_t i = 0; i < kStateHeaderWords; ++i) r.state[i] = s[i];
  for (uint32_t i = kStateHeaderWords; i < kStateWords; ++i) r.state[i] = Swap32(s[i]);
  if (c.const_payload != kNoPayload) {
    const uint32_t* k = payload + c.const_payload;
    for (uint32_t i = 0; i < kConstWords; ++i) r.consts[i] = Swap32(k[i]);
    r.have_consts = true;
    ++r.const_uploads;
  }
  if (c.const_payload != kNoPayload) r.alu_dirty = true;
  if (!std::equal(r.bool_loop.begin(), r.bool_loop.end(), r.state.begin() + kStateBoolLoop)) {
    std::copy_n(r.state.begin() + kStateBoolLoop, kBoolLoopWords, r.bool_loop.begin());
    r.shared_dirty = true;
  }
  lap(0);
  if (r.recording && g_memory) PrepareTextures(r);
  lap(1);
  UploadConstants(r);
  lap(2);
  if (r.recording && g_memory) PrepareVertices(r, c);
  lap(3);
  const uint64_t done_before = r.draws_done;
  if (r.recording && r.draw_vertices_ok && r.layout && r.draw_consts.vs && r.draw_consts.ps &&
      r.draw_consts.shared && kDrawEnabled)
    RecordDraw(r, c);
  lap(4);
  if (r.trace) (r.draws_done != done_before ? r.trace_draws : r.trace_skipped)++;
  if (!r.have_consts) ++r.draws_without_consts;
  if (!r.state[kStateVertexShader] || !r.state[kStatePixelShader]) ++r.draws_no_shader;
  if (r.shader_pairs.size() < 65536)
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
      fmt::format("; copias entre superficies: {:.1f} hechas, {:.1f} sin hacer (formato o pitch "
                  "distintos)", g_surface_copies / f, g_surface_skipped / f) +
      fmt::format("; resolves: {:.1f} copiados en la GPU, {:.1f} de profundidad sin hacer, {:.1f} con "
                  "destino no válido, {} destinos, {:.1f} lecturas de textura desde ellos",
                  r.resolve_copies / f, r.resolve_skipped_depth / f, r.resolve_bad_dest / f,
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
      if (r.trace && !r.trace_log.empty()) {
        TraceEvent(r, fmt::format("SWAP front 0x{:08X}", c.a));
        r.trace = false;
        REXLOG_WARN("AC6 VK traza de un cuadro:\n{}", r.trace_log);
      } else if (r.trace) {
        r.trace_log = "  (inicio)\n";
      }
      RequestDump(r, c);
    }
    if (!r.recording) BeginFrame(r);  // también los cuadros sin órdenes cuentan
    EndFrame(r);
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
      for (uint32_t i = 0; i < 5; ++i)
        if ((c.mask >> i) & 1)
          if (Image* img = Lookup(r, r.bound_keys[i])) ModelWrite(r, *img);
      break;
    case CmdType::kClear: {
      if (r.trace) TraceEvent(r, fmt::format("BORRADO flags 0x{:X} rects {} en [{}]", c.flags, c.rect_count, BoundText(c)));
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
        TraceEvent(r, fmt::format("RESOLVE flags 0x{:X} de [{}] a textura 0x{:08X}", c.flags, BoundText(c), c.a));
      ++r.resolves;
      if (r.recording) ResolveToTexture(r, c);
      // Paso 8: el Resolve copia y luego borra la EDRAM de origen con los valores del juego
      // (0x100: color con pClearColor; 0x200: profundidad y stencil con ClearZ/ClearStencil),
      // limitado al rectángulo de origen si lo hay.
      if (c.flags & 0x300) {
        ++r.resolve_clears;
        // En el tiling el rectángulo de origen es el del bloque: se borra la superficie entera
        // (el Resolve llega una vez por bloque y cubre entre todos la superficie completa).
        Cmd clear = c;
        if (r.tiling) clear.rect_count = 0;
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
        RebindKeys(r);
      }
      // Borrado al empezar el tiling (mismos bits que Clear), a superficie completa: los
      // rectángulos de c.rects son los bloques de tiling, no zonas de borrado.
      Cmd whole = r.tiling ? Expanded(r, c) : c;
      whole.rect_count = 0;
      for (uint32_t i = 0; i < 4; ++i)
        if (((c.mask >> i) & 1) && ((c.flags >> i) & 1))
          if (Image* img = Lookup(r, whole.keys[i])) ClearImage(r, *img, whole, false, false);
      const bool depth = c.flags & 0x10, stencil = c.flags & 0x20;
      if ((depth || stencil) && (c.mask & 0x10))
        if (Image* img = Lookup(r, whole.keys[4])) ClearImage(r, *img, whole, depth, stencil);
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
      "cuadro; {} registros descartados",
      r.frames / secs, r.images.size(), double(r.image_bytes) / (1024.0 * 1024.0),
      double(g_draws.exchange(0)) / f, r.binds / f, r.color_clears / f, r.depth_clears / f,
      r.rect_clears / f, r.resolves / f, r.resolve_clears / f, r.copies / f, r.copies_saved / f,
      r.gpu_samples ? r.gpu_ms_sum / double(r.gpu_samples) : 0.0, r.gpu_ms_max,
      r.busy_us / f / 1000.0, g_dropped.load());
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
  g_surface_copies = g_surface_skipped = 0;
  r.resolve_copies = r.resolve_skipped_depth = r.resolve_bad_dest = r.tex_from_resolve = 0;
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
    for (const Cmd& c : local) Process(*g_r, c, local_payload.data());
    g_r->busy_us += uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(
                                 std::chrono::steady_clock::now() - t0).count());
    local.clear();
    local_payload.clear();
    MaybeReport(*g_r);
  }
}

void Destroy(Renderer& r) {
  if (r.queue) WaitIdle(r);
  r.crumbs.Shutdown();
  r.images.clear();
  // Pasos 12-14: todo lo creado con el dispositivo, antes que él.
  r.pipelines.clear();
  r.framebuffers.clear();
  r.resolved.clear();
  r.dumps.clear();
  r.modules.clear();
  r.layout.reset();
  r.vertex_buffers.clear();
  r.retired.clear();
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
                  std::vector<uint8_t> memory, uint32_t frames) {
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
    if (++g_cap.frames < g_cap.wanted) return;
    g_cap.on = false;
    g_cap.done = true;
    g_cap_writer = std::thread(WriteCapture, g_cap.path, std::move(g_cap.cmds),
                               std::move(g_cap.payload), std::move(g_cap.memory), g_cap.frames);
    return;
  }
  ++g_cap.frame;
  const double secs =
      std::chrono::duration<double>(std::chrono::steady_clock::now() - g_cap.start_time).count();
  if (secs < REXCVAR_GET(ac6_vk_capture_start)) return;
  // La memoria ya está reservada y tocada (Initialize): la copia es solo el memcpy.
  if (g_cap.memory.size() == kPhysicalMemorySize)
    std::memcpy(g_cap.memory.data(), g_memory->physical_membase(), kPhysicalMemorySize);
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
  std::fclose(f);
  if (!ok) {
    REXLOG_ERROR("AC6 VK reproducción: {} está incompleta", path);
    return false;
  }

  auto r = CreateRenderer();
  if (!r) return false;
  r->report = false;
  const int32_t loops = std::max(1, REXCVAR_GET(ac6_vk_replay_loops));
  const bool renderdoc =
      debug::StartCapture(r->iface.get(), fs_path.parent_path().string() + "/" +
                                              fs_path.stem().string());
  const auto t0 = std::chrono::steady_clock::now();
  for (int32_t l = 0; l < loops; ++l)
    for (const Cmd& c : cmds) Process(*r, c, payload.data());
  if (r->recording) EndFrame(*r);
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
  r->iface = plume::CreateVulkanInterface();
  if (r->iface) r->device = r->iface->createDevice();
  if (r->device) r->queue = r->device->createCommandQueue(plume::RenderCommandListType::DIRECT);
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
    s.queries = r->device->createQueryPool(2);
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
        plume::RenderBufferDesc::UploadBuffer(kVertexRing, plume::RenderBufferFlag::VERTEX));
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
  if (mode != "sombra") {
    REXLOG_WARN("AC6 VK: modo '{}' aún no existe (solo 'sombra')", mode);
    return;
  }
  auto r = CreateRenderer();
  if (!r) return;
  const auto& d = r->device->getDescription();
  REXLOG_WARN("AC6 VK: renderer propio en modo sombra sobre plume ({}, {} MB)", d.name,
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
  g_r = r.release();
  g_stop = false;
  g_thread = std::thread(ThreadMain);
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
  Destroy(*g_r);
  REXLOG_WARN("AC6 VK: renderer propio cerrado; {}", debug::Summary());
  delete g_r;
  g_r = nullptr;
}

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

void OnDraw(uint32_t device, uint32_t prim, bool indexed, uint32_t start, uint32_t count,
            const uint8_t* base) {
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
  std::array<uint32_t, kStateWords> state;
  const uint32_t vs = U32(base, device + native::kDevVertexShader);
  const uint32_t ps = U32(base, device + native::kDevPixelShader);
  const uint32_t ib = U32(base, device + native::kDevIndexBuffer);
  state[kStateVertexShader] = vs;
  state[kStatePixelShader] = ps;
  state[kStateIndexBuffer] = ib;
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
  std::array<uint32_t, kConstWords> consts;
  std::memcpy(consts.data(), base + device + native::kAluConstants.offset, 4 * kConstWords);
  ApplyLiterals(base, vs, native::kVsHeader, native::kVsLiteralBase, consts.data());
  ApplyLiterals(base, ps, native::kPsHeader, native::kPsLiteralBase, consts.data());
  const bool force = g_force_consts.exchange(false, std::memory_order_relaxed);
  const bool changed = force || !g_have_last_consts ||
                       std::memcmp(consts.data(), g_last_consts.data(), 4 * kConstWords) != 0;
  if (changed) {
    g_last_consts = consts;
    g_have_last_consts = true;
  }
  Cmd d{CmdType::kDraw};
  d.a = prim;
  d.b = count;
  d.c = start;
  d.flags = indexed;
  Push(d, state.data(), kStateWords, changed ? consts.data() : nullptr, changed ? kConstWords : 0);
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

void OnResolve(uint32_t device, uint32_t flags, uint32_t source_rect, uint32_t dest_texture,
               uint32_t clear_color, float z, uint32_t stencil, const uint8_t* base) {
  if (!Active() || !device) return;
  Cmd c{CmdType::kResolve};
  ReadBound(device, base, c);
  c.flags = flags;
  c.a = dest_texture;
  if (flags & 0x300) {
    if (source_rect) {
      c.rect_count = 1;
      for (uint32_t j = 0; j < 4; ++j) c.rects[0][j] = int32_t(U32(base, source_rect + 4 * j));
    }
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

void OnSwap(uint32_t device, uint32_t front_buffer, const uint8_t* base) {
  if (!Active() || !device) return;
  g_swap_seen.store(true, std::memory_order_relaxed);
  Cmd c{CmdType::kSwap};
  ReadBound(device, base, c);
  c.a = front_buffer;
  Push(c);
  g_have_last_bind = false;
  CaptureOnFrame();
}

void OnBeginTiling(uint32_t device, uint32_t flags, uint32_t count, uint32_t rects,
                   uint32_t clear_color, float z, const uint8_t* base) {
  if (!Active() || !device) return;
  Cmd c{CmdType::kTilingBegin};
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

}  // namespace ac6::vk
