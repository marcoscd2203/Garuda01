#pragma once
// Interno del renderer Vulkan propio (src/vk/ac6_vk*.cpp): tipos, estado compartido y
// declaraciones. Lo generó partir ac6_vk.cpp en piezas (cola, superficies, texturas, pipelines y draws).
// Código propio.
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
REXCVAR_DECLARE(double, ac6_vk_trace_at);
REXCVAR_DECLARE(double, ac6_vk_dump_seconds);
REXCVAR_DECLARE(double, ac6_exposure_speed);
REXCVAR_DECLARE(std::string, ac6_vk_exposure_log);
REXCVAR_DECLARE(bool, ac6_vk_vram_vertices);
REXCVAR_DECLARE(bool, ac6_vk_pm4_consts);
REXCVAR_DECLARE(bool, ac6_vk_draws);
REXCVAR_DECLARE(std::string, ac6_vk_renderer);
REXCVAR_DECLARE(bool, ac6_sin_d3d12);
REXCVAR_DECLARE(double, ac6_vk_scale);
REXCVAR_DECLARE(std::string, ac6_upscale_quality);
REXCVAR_DECLARE(int32_t, draw_resolution_scale_x);
REXCVAR_DECLARE(int32_t, window_height);
REXCVAR_DECLARE(bool, ac6_precache_only);
REXCVAR_DECLARE(bool, ac6_vk_pipelines_only);
REXCVAR_DECLARE(std::string, ac6_vk_shader_blobs);
REXCVAR_DECLARE(bool, fullscreen);
REXCVAR_DECLARE(std::string, present_effect);
REXCVAR_DECLARE(std::string, ac6_fsr3_output);
REXCVAR_DECLARE(int32_t, anisotropic_override);
REXCVAR_DECLARE(bool, ac6_vk_gamma);
REXCVAR_DECLARE(bool, ac6_vk_pass_times);
REXCVAR_DECLARE(std::string, ac6_vk_capture);
REXCVAR_DECLARE(double, ac6_vk_capture_start);
REXCVAR_DECLARE(bool, ac6_vk_capture_flight);
REXCVAR_DECLARE(bool, ac6_vk_dump_vs_constants);
REXCVAR_DECLARE(std::string, ac6_vk_skip_ps);
REXCVAR_DECLARE(std::string, ac6_vk_skip_draws);
REXCVAR_DECLARE(int32_t, ac6_vk_dump_draw);
REXCVAR_DECLARE(std::string, ac6_vk_replay_dump);
REXCVAR_DECLARE(int32_t, ac6_vk_capture_frames);
REXCVAR_DECLARE(bool, ac6_vk_capture_memory);
REXCVAR_DECLARE(std::string, ac6_vk_replay);
REXCVAR_DECLARE(int32_t, ac6_vk_replay_loops);

namespace plume {
std::unique_ptr<RenderInterface> CreateVulkanInterface();
bool ac6HasResizableBar(RenderDevice* device);
// Tarjeta y controlador (fabricante, modelo, versión y UUID de la caché de pipelines): si cambia, la caché no vale.
std::string ac6DeviceIdentity(RenderDevice* device);
void ac6LoadPipelineCache(RenderDevice* device, const void* data, size_t size);
std::vector<uint8_t> ac6SavePipelineCache(RenderDevice* device, bool destroy);
}

namespace rex::graphics {
extern void (*ac6_wait_recorded)();  // command_processor.cpp
extern bool (*ac6_replaces_gpu)();
}

namespace ac6::vk::detail {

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
  uint64_t movie = 0;  // kSwap: video del disco dibujado ((posición << 32) | cuadro), 0 si no hay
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
std::string Describe(const SurfKey& k);
uint32_t Swap32(uint32_t v);
uint32_t U32(const uint8_t* base, uint32_t a);

// Memoria del juego desde el hilo de grabación: las direcciones físicas (0xA0000000 en adelante)
// se leen por la vista física, que también existe en la reproducción.
inline rex::memory::Memory* g_memory = nullptr;
const uint8_t* Guest(uint32_t a);
uint32_t G32(uint32_t a);
SurfKey ReadKey(uint32_t object, bool depth, const uint8_t* base);
void ReadBound(uint32_t device, const uint8_t* base, Cmd& c);

// ---------------------------------------------------------------------------------------------
// Estado compartido con el hilo del juego

inline std::mutex g_queue_mutex;
inline std::condition_variable g_queue_cv;
// Avisa al hilo del juego de que el de grabación se ha llevado la cola (había sitio de nuevo).
inline std::condition_variable g_space_cv;
inline bool g_presenting = false, g_replaces = false;
inline std::atomic<uint64_t> g_pushed{0}, g_processed{0};
inline std::condition_variable g_done_cv;
inline std::mutex g_done_mutex;
inline std::vector<Cmd> g_queue;
inline std::vector<uint32_t> g_payload;  // paso 9: instantáneas de los Cmd de g_queue (mismo lote)
inline bool g_stop = false;
inline std::atomic<bool> g_active{false};
inline std::atomic<uint64_t> g_draws{0}, g_dropped{0}, g_queue_waits{0};
inline std::atomic<uint64_t> g_pm4_consts{0}, g_pm4_misses{0};
inline std::array<std::atomic<uint32_t>, 128> g_pm4_ops{};  // depuración: paquetes tipo 3 por código
inline std::array<std::atomic<uint32_t>, 8> g_pm4_ctypes{};  // SET_CONSTANT por tipo
inline std::atomic<uint32_t> g_pm4_t0{0}, g_pm4_t0_alu{0}, g_pm4_bad{0};
inline bool g_frame_debug_dump = false;  // constantes leídas del búfer PM4
// Último enlace encolado (para no encolar uno por draw).
inline Cmd g_last_bind{CmdType::kBind};
inline bool g_have_last_bind = false;
inline std::atomic<bool> g_swap_seen{false};
inline std::atomic<bool> g_force_consts{false};  // paso 9: el próximo draw manda las constantes enteras  // el juego ya llama a Swap: el cuadro lo marca Swap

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
inline CaptureState g_cap;
inline std::thread g_cap_writer;
uint32_t AppendPayload(std::vector<uint32_t>& v, const uint32_t* data, uint32_t words);
void Push(const Cmd& c, const uint32_t* state = nullptr, uint32_t state_words = 0,
          const uint32_t* consts = nullptr, uint32_t const_words = 0);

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
  bool hd_pending = false;  // su versión HD se está leyendo del disco: se cambia cuando llegue
  uint32_t glyph_generation = 0;  // icono de botón: estilo con el que se hizo (0 = no es icono)
  uint32_t base_address = 0, base_bytes = 0;
  uint64_t bytes = 0;  // lo que ocupa en VRAM (todos los niveles), para el presupuesto del caché
};
struct RetiredTexture {
  std::unique_ptr<plume::RenderTexture> texture;
  std::unique_ptr<plume::RenderTextureView> view;
  uint32_t descriptor, dim;
  uint64_t frame;
};

inline std::atomic<int64_t> g_gpu_wait_us{0};  // lo que esperó la grabación a la GPU (para los cuadros lentos)
inline std::atomic<uint64_t> g_session_gpu_us{0}, g_session_gpu_samples{0}, g_session_busy_us{0};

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
  // Hilo creado al iniciar el renderizador: crearlo más tarde puede esperar segundos al cargador de DLL
  // de Windows si DLSS está cargando las suyas (pasaba en el menú, ~1,5 s con la grabación parada).
  void Start() { if (!thread_.joinable()) thread_ = std::jthread([this](std::stop_token st) { Run(st); }); }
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

// Copias de vértices dinámicos al anillo del cuadro en otro hilo (~11 MB por cuadro en vuelo, 0,7 ms
// que el hilo de grabación se ahorra). La grabación las entrega por tandas y, antes de enviar algo a
// la GPU, espera a que estén todas (Wait). Solo para orígenes en la memoria del juego.
class VertexCopier {
 public:
  struct Job {
    uint8_t* dst;
    const uint8_t* src;
    uint32_t bytes, endian;
  };
  void Push(const Job& j) {
    local_.push_back(j);
    local_bytes_ += j.bytes;
    if (local_bytes_ >= (512u << 10)) Flush();
  }
  void Flush() {
    if (local_.empty()) return;
    {
      std::lock_guard lock(mutex_);
      queue_.insert(queue_.end(), local_.begin(), local_.end());
      ++pushed_;
    }
    local_.clear();
    local_bytes_ = 0;
    if (!thread_.joinable()) thread_ = std::jthread([this](std::stop_token st) { Run(st); });
    ready_.notify_one();
  }
  void Start() { if (!thread_.joinable()) thread_ = std::jthread([this](std::stop_token st) { Run(st); }); }
  // Antes de enviar a la GPU (o de tocar memoria del juego ya encolada): todo copiado.
  void Wait() {
    Flush();
    std::unique_lock lock(mutex_);
    done_cv_.wait(lock, [&] { return done_ == pushed_; });
  }

 private:
  void Run(std::stop_token st);
  std::vector<Job> local_, queue_;
  uint32_t local_bytes_ = 0;
  uint64_t pushed_ = 0, done_ = 0;
  std::mutex mutex_;
  std::condition_variable_any ready_;
  std::condition_variable done_cv_;
  std::jthread thread_;
};

struct Renderer {  std::unique_ptr<plume::RenderInterface> iface;
  std::unique_ptr<plume::RenderDevice> device;
  bool copy_vertices_async = true;  // ac6_vk_async_vertices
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
  // Memoria de vídeo ya reservada para las texturas del juego (ac6_vk_texture_reserve_mb): sin ella, la textura que
  // no cabe en los bloques de VMA espera a que el driver reserve y limpie uno nuevo (~80 ms en el inicio de misión).
  std::unique_ptr<plume::RenderPool> texture_pool;
  // Lo mismo para los destinos de render y de resolve (ac6_vk_target_reserve_mb): crearlos en vuelo pedía un bloque
  // nuevo al driver (vkAllocateMemory) con el hilo de grabación parado 60-400 ms.
  std::unique_ptr<plume::RenderPool> target_pool;
  // Y para los búferes de vértices que se crean al aparecer un objeto (ac6_vk_vertex_reserve_mb), por el mismo motivo.
  std::unique_ptr<plume::RenderPool> vertex_pool;
  std::unordered_map<uint64_t, GuestTexture> textures;
  // Huellas de texturas nuevas calculadas en paralelo antes de grabar el lote (PrefetchTextures), por clave.
  struct PreHash {
    uint64_t hash;
    uint32_t base_address, base_size, mip_address, mip_size;
    // Si se preparó entera: niveles ya sin tiling en `staging` (desde `staging_at`, reservado en el cuadro
    // `staging_frame`) e imagen y vista ya creadas; GetTexture solo graba la copia.
    plume::RenderBuffer* staging = nullptr;
    uint64_t staging_at = 0, staging_bytes = 0, staging_frame = 0;
    std::unique_ptr<plume::RenderTexture> texture;
    std::unique_ptr<plume::RenderTextureView> view;
  };
  std::unordered_map<uint64_t, PreHash> tex_prehash;
  // Caché de texturas según el equipo (AutoReserves): sin pasar de `tex_cache_budget` bytes, una textura sin
  // usar sigue en VRAM hasta `cache_keep_frames` cuadros (volver a una zona no la sube otra vez); por encima, a los
  // 600 cuadros, como antes. Los búferes de vértices usan el mismo plazo según la RAM.
  uint64_t tex_cache_budget = 512ull << 20, tex_cache_bytes = 0;
  uint64_t cache_keep_frames = 600, vb_keep_frames = 600;
  uint64_t tex_prepared = 0;  // texturas nuevas preparadas enteras en paralelo (PrefetchTextures)
  uint64_t tex_prehashed = 0;
  Checker checker;
  VertexCopier copier;  // al final de lo que usa el anillo: se para antes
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
  // Recurso inactivo cuando el juego alterna color y profundidad en la misma dirección.
  std::unordered_map<uint32_t, Resolved> resolve_alternates;
  // Resolve de profundidad: pase propio que lee la muestra 0 y la escribe en R32_FLOAT.
  struct DepthPass {
    bool tried = false, ok = false;
    std::unique_ptr<plume::RenderShader> vs, ps[2];  // [0] sin MSAA, [1] con MSAA
    std::unique_ptr<plume::RenderPipelineLayout> layout;
    std::unique_ptr<plume::RenderDescriptorSet> set;  // una textura por imagen (por su índice)
    std::unique_ptr<plume::RenderPipeline> pipeline[2];
    std::unique_ptr<plume::RenderPipelineLayout> transfer_layout;
  } depth_pass;
  // E1.1: rampa de gamma del juego aplicada a la imagen presentada.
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
  uint64_t resolve_targets_created = 0, resolve_targets_reused = 0;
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
  // Reescalado temporal (lo aplica la composición): jitter, matrices y fuentes del cuadro.
  bool jitter_on = false;
  bool fsr_frame = false;  // se captura la interfaz aparte
  float jitter_x = 0, jitter_y = 0;
  present::FsrFrame fsr;
  uint32_t fsr_depth = 0, fsr_color[2] = {};  // direcciones de los resolves
  // Vista-proyección del draw en curso: solo cuenta si el draw va a la vista de la cámara (se sabe al grabarlo).
  bool fsr_cam_pending = false;
  std::array<float, 16> fsr_cam_vp{};
  std::unordered_map<uint32_t, std::pair<uint64_t, uint8_t>> fsr_matrix;  // VS -> 1: usa c218-c221, 2: y c168-c170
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
    // Reabierta tras un resolve (fundido encima, p. ej. al empezar la misión): destino del resolve anterior,
    // que vale si no llega otro. `cleared`: la superficie se borró tras el resolve (no se puede reabrir).
    uint32_t reopened = 0;
    bool cleared = false;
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

inline Renderer* g_r = nullptr;

inline std::thread g_thread;
plume::RenderFormat ColorFormat(uint32_t f);
bool Is64bpp(const SurfKey& k);
int OutputHeight();
double Scale();
void Transition(Renderer& r, Image& img, plume::RenderTextureLayout layout);
Image* GetImage(Renderer& r, const SurfKey& k);
Image* Lookup(Renderer& r, const SurfKey& k);

// Paso 16: trae a `dst` las filas de EDRAM que comparte con `src`. Solo entre superficies del
// mismo formato, pitch y MSAA (la reinterpretación entre formatos queda para más adelante).
inline uint64_t g_surface_copies = 0, g_surface_skipped = 0;
void ClearImage(Renderer& r, Image& img, const Cmd& c, bool clear_depth, bool clear_stencil);
inline uint64_t g_surface_clears = 0;
bool TransferTiles(Renderer& r, Image& dst, Image& src, const std::vector<uint32_t>& tiles);
void CopySurface(Renderer& r, Image& dst, Image& src, const std::vector<uint32_t>& tiles);
void TakeTiles(Renderer& r, Image& img, std::map<uint32_t, std::vector<uint32_t>>* sources);

// Dibujo en una superficie: si sus bloques de EDRAM los escribió otra, se trae ese contenido (una
// copia por origen, paso 16), salvo que se haya borrado antes.
bool PrepareDepthPass(Renderer& r);
void TraceEvent(Renderer& r, const std::string& what);
void SyncAlias(Renderer& r, Image& img);
void ModelWrite(Renderer& r, Image& img);
void ModelRead(Renderer& r, Image& img);
uint32_t TransferKind(const SurfKey& k);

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
std::string TransferHlsl(bool dms, bool sms, bool depth);


// Trae a `dst` los bloques `tiles` (relativos a su base) cuyo contenido escribió `src`, con la
// disposición de muestras de la EDRAM: sirve entre MSAA, pitch y formatos de 32 bits distintos. El
// stencil no se transfiere.
void PassMark(Renderer& r, const std::string& name);
bool PassTimes();
bool TransferTiles(Renderer& r, Image& dst, Image& src, const std::vector<uint32_t>& tiles);
void PassMark(Renderer& r, const std::string& name);
bool PassTimes();
void Retire(Renderer& r, FrameSlot& s);
void WaitIdle(Renderer& r);
void WriteDump(Renderer::Dump& d);
void TraceFlush(Renderer& r);
void TraceEvent(Renderer& r, const std::string& what);
std::string BoundText(const Cmd& c);
void DumpResolved(Renderer& r, const Renderer::Resolved& res, const std::string& path);
void DumpImage(Renderer& r, Image& img, const std::string& path);
void RequestDump(Renderer& r, const Cmd& c);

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
inline Trash g_trash;
void BeginFrame(Renderer& r);
void EndFrame(Renderer& r);
void ClearImage(Renderer& r, Image& img, const Cmd& c, bool clear_depth, bool clear_stencil);

void CopySwapped(uint8_t* dst, const uint8_t* src, size_t bytes, uint32_t endian);
inline void VertexCopier::Run(std::stop_token st) {
  std::vector<Job> work;
  while (!st.stop_requested()) {
    uint64_t batches;
    {
      std::unique_lock lock(mutex_);
      if (!ready_.wait(lock, st, [&] { return !queue_.empty(); })) return;
      work.swap(queue_);
      batches = pushed_;
    }
    for (const Job& j : work) CopySwapped(j.dst, j.src, j.bytes, j.endian);
    work.clear();
    {
      std::lock_guard lock(mutex_);
      if (queue_.empty()) done_ = batches;
    }
    done_cv_.notify_all();
  }
}
std::optional<plume::RenderFormat> TextureFormatOf(uint32_t format);
plume::RenderSwizzle SwizzleOf(uint32_t s);
uint32_t GetSampler(Renderer& r, const rex::graphics::xenos::xe_gpu_texture_fetch_t& f);

inline thread_local std::vector<uint8_t> r_scratch;
// Reparte [0, count) en tandas entre los núcleos (solo merece la pena con bastantes datos).
// Reparte n tareas entre un grupo fijo de hilos de la CPU (uno menos que los núcleos lógicos; el que llama
// también trabaja). Sin crear hilos en cada llamada. Desde un hilo del grupo, o con el grupo ocupado por
// otra llamada, se hace en el hilo que llama.
void RunParallel(size_t n, const std::function<void(size_t)>& fn);
template <typename F>
void ParallelBands(uint32_t count, uint32_t band, uint64_t bytes, F&& fn) {
  if (bytes < 256 * 1024 || count <= band) {
    fn(0u, count);
    return;
  }
  const size_t parts = (size_t(count) + band - 1) / band;
  RunParallel(parts, [&](size_t k) {
    const uint32_t a = uint32_t(k) * band;
    fn(a, std::min(a + band, count));
  });
}
// Tamaños de una textura del juego y de sus niveles.
struct TextureShape {
  uint32_t width, height, depth, layers;  // del nivel 0
  uint32_t levels;                        // niveles que se suben (desde el 0)
  uint32_t base_address, mip_address;     // físicas; 0: sin nivel base o sin mips
  rex::graphics::texture_util::TextureGuestLayout layout;
};
TextureShape ShapeOf(const rex::graphics::xenos::xe_gpu_texture_fetch_t& f, uint32_t dim);
bool UntileLevel(const rex::graphics::xenos::xe_gpu_texture_fetch_t& f, const TextureShape& t, uint32_t dim,
                 uint32_t level, const rex::graphics::FormatInfo& info, uint8_t* out);
bool PrepareDepthPass(Renderer& r);
bool PrepareGammaPass(Renderer& r);
plume::RenderTexture* ApplyGamma(Renderer& r, Renderer::Resolved& src, bool disc_movie);
// Crea un destino de render o de resolve en la memoria reservada si cabe; si no, como siempre.
std::unique_ptr<plume::RenderTexture> CreateTargetTexture(Renderer& r, const plume::RenderTextureDesc& desc);
void RetireResolved(Renderer& r, Renderer::Resolved& d);
uint32_t ResolvedView(Renderer& r, Renderer::Resolved& d, uint32_t sw);

// Zona que copia un Resolve, en píxeles del juego: rectángulo de origen y punto de destino.
struct ResolveArea { int32_t sx, sy, dx, dy, w, h; };
ResolveArea AreaOf(const Cmd& c, const Image& src, uint32_t dw, uint32_t dh);
Cmd AliasResolve(Renderer& r, const Cmd& c, const Image& src);

uint64_t SampleHash(const uint8_t* p, uint32_t size);
void NoteGuest(Renderer& r, Renderer::Resolved& d, const rex::graphics::xenos::xe_gpu_texture_fetch_t& f,
               uint32_t base);
bool ResolveDepth(Renderer& r, const Cmd& c);
uint32_t ScaledTexels(double n, double sc);
void ResolveToTexture(Renderer& r, const Cmd& c);
uint64_t SampleHash(const uint8_t* p, uint32_t size);

const shaders::Translated* FindShader(Renderer& r, uint32_t object);
uint32_t Reg(const Renderer& r, uint32_t reg);
float RegF(const Renderer& r, uint32_t reg);
void TraceRect(Renderer& r, bool done);
uint32_t DxgiOf(plume::RenderFormat f);
std::pair<StagingChunk*, uint64_t> AllocStaging(Renderer& r, uint64_t bytes);
uint32_t GetTexture(Renderer& r, const rex::graphics::xenos::xe_gpu_texture_fetch_t& f, uint32_t dim);
// Antes de grabar un lote: huellas en paralelo de las texturas que aún no existen (entrada a una misión).
void PrefetchTextures(Renderer& r, const std::vector<Cmd>& cmds, const uint32_t* payload);
void PrepareTextures(Renderer& r);

// Paso 14: los draws se graban de verdad (se puede apagar para aislar fallos).
#define kDrawEnabled REXCVAR_GET(ac6_vk_draws)
uint32_t Reg(const Renderer& r, uint32_t reg);
float RegF(const Renderer& r, uint32_t reg);
plume::RenderBlend BlendOf(uint32_t f);
plume::RenderBlendOperation BlendOpOf(uint32_t f);
plume::RenderComparisonFunction CompareOf(uint32_t f);
plume::RenderStencilOp StencilOpOf(uint32_t f);
plume::RenderShader* GetModule(Renderer& r, const shaders::Translated& t);
plume::RenderPrimitiveTopology TopologyOf(uint32_t prim, bool terrain_hd);

// Pipeline de una clave (ver Draw): solo depende de ella y de los módulos, para poder precrearlo.
constexpr size_t kPipelineWords = 14;
std::unique_ptr<plume::RenderPipeline> BuildPipeline(plume::RenderDevice* device, plume::RenderPipelineLayout* layout,
                                                     const uint64_t* kw, plume::RenderShader* vsm,
                                                     plume::RenderShader* psm);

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
  std::atomic<int> workers{0};          // hilos de PipelineWorker aún vivos (la precarga del compilador espera a 0)
  std::atomic<uint32_t> dropped{0};     // claves sin shader descartadas (solo precarga del compilador)
  FILE* file = nullptr;
};
inline PipelineStore g_pipes;
constexpr uint64_t kPipelineMagic = 0x31304B5650364341ull;
std::unique_ptr<plume::RenderPipeline> TakePrebuilt(uint64_t key);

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
inline AsyncPipelines g_async_pipes;
std::unique_ptr<plume::RenderPipeline> AsyncPipeline(plume::RenderDevice* device, plume::RenderPipelineLayout* layout,
                                                     uint64_t key, const uint64_t* kw, plume::RenderShader* vs,
                                                     plume::RenderShader* ps);
void StopAsyncPipelines();
void RecordPipeline(uint64_t key, const uint64_t* kw);

void SavePipelineCache(plume::RenderDevice* device, bool destroy);
void PipelineWorker(plume::RenderDevice* device, plume::RenderPipelineLayout* layout, bool boost);
std::filesystem::path DriverCacheFile();
void LoadPipelineCache(Renderer& r);

inline std::mutex g_driver_cache_mutex;
void SavePipelineCache(plume::RenderDevice* device, bool destroy);
void StartPipelineStore(Renderer& r);
void PrecacheAndExit();
[[noreturn]] void PipelinesOnlyAndExit(Renderer& r);
void StopPipelineStore();
const shaders::Translated* FindShader(Renderer& r, uint32_t object);
uint32_t ExpandRects(Renderer& r, const Cmd& c);
void BindIndices(Renderer& r, plume::RenderCommandList& list, const plume::RenderBuffer* buffer,
                 plume::RenderFormat format);
double HudScale();
void BeginHud(Renderer& r, Image& color);
bool HudBlend(uint32_t blend, uint32_t& out);
bool PrepareIds(Renderer& r);

constexpr uint64_t kProfEvery = 16;
void RecordDraw(Renderer& r, const Cmd& c);
std::optional<plume::RenderFormat> VertexFormatOf(uint32_t format);
void CopySwapped(uint8_t* dst, const uint8_t* src, size_t bytes, uint32_t endian);
// async: el origen es memoria del juego y la copia puede hacerla el hilo de copias.
uint32_t RingVertices(Renderer& r, const uint8_t* guest, uint32_t size, uint32_t endian, bool async = false);
VertexSlice GetVertexBuffer(Renderer& r, uint32_t address, uint32_t size, uint32_t endian,
                            const std::function<std::pair<uint32_t, uint32_t>(bool)>& used_fn);
std::pair<uint32_t, uint32_t> NeededVertices(Renderer& r, const Cmd& c);

uint32_t ExpandRects(Renderer& r, const Cmd& c);
void PrepareVertices(Renderer& r, const Cmd& c);
uint64_t RingAlloc(Renderer& r, uint32_t bytes, uint8_t*& out);
void UploadConstants(Renderer& r);
uint32_t TerrainRing();

constexpr uint64_t kTerrainVs[2] = {0x82424A2736C4DA97ull, 0x186034317690467Aull};
constexpr uint64_t kCompositorPs = 0x24B2D8392DE1D3F6ull, kTrailPs = 0xC48E117B47295D75ull;
constexpr uint64_t kFlareVsCode = 0xADF9AFC4C10921B9ull;
uint64_t VsCodeHash(Renderer& r);
void ReplayPending(Renderer& r, std::vector<Renderer::PendingDraw>& draws, plume::RenderFramebuffer* fb);
void FlushHud(Renderer& r);
void FlushIds(Renderer& r);
void PrepareFsr(Renderer& r, uint32_t front, uint32_t width, uint32_t height);
void RecordFsrDraw(Renderer& r, const Cmd& c);

constexpr uint64_t kEyeAdaptPs = 0x3BB77DFC9EF51EABull;
void ApplyGameFixes(Renderer& r, Cmd& c);
void ProcessDraw(Renderer& r, const Cmd& c_in, const uint32_t* payload);
std::string StateSummary(const Renderer& r, double f);
SurfKey Expand(Renderer& r, const SurfKey& k);
Cmd Expanded(Renderer& r, const Cmd& c);
void RebindKeys(Renderer& r);
void Process(Renderer& r, const Cmd& c_in, const uint32_t* payload);
std::string HookSummary(const Renderer& r, double f);
void MaybeReport(Renderer& r);
void ThreadMain();
void Destroy(Renderer& r);
void WriteCapture(std::string path, std::vector<Cmd> cmds, std::vector<uint32_t> payload,
                  std::vector<uint8_t> memory, std::vector<uint8_t> patches, uint32_t frames);
void CaptureOnFrame();
std::optional<uint64_t> HashImage(Renderer& r, Image& img);

std::unique_ptr<Renderer> CreateRenderer();
bool RunReplay(const std::string& path, rex::memory::Memory* memory);
std::unique_ptr<Renderer> CreateRenderer();

}  // namespace ac6::vk::detail
