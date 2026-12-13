// Renderer Vulkan propio: estado de mezcla, profundidad y topología a plume, creación de pipelines (asíncrona y en
// la precarga) y caché de pipelines del controlador. Tipos y estado compartido en ac6_vk_internal.h. Código propio.
#include "ac6_vk_internal.h"

#include <rex/filesystem/devices/disc_preload.h>

namespace ac6::vk::detail {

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
}  // "AC6PVK01"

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
// Pantalla de preparación del primer inicio (el juego aún no ha arrancado): hilos extra a prioridad normal.
std::atomic<bool> g_prep{false};
std::atomic<bool> g_prep_idle{false};   // un hilo extra recorrió la lista sin nada que crear con el pack ya leído
std::atomic<int> g_prep_building{0};
std::atomic<uint32_t> g_prep_total{0};

void PipelineWorker(plume::RenderDevice* device, plume::RenderPipelineLayout* layout, bool boost) {
  // Precarga del compilador (ac6_vk_pipelines_only): no hay juego al que dejar CPU ni shaders que vayan a llegar
  // después: prioridad normal, sin esperas de 2 s y las claves sin shader se descartan al acabar de leer el pack.
  static const bool only_mode = REXCVAR_GET(ac6_vk_pipelines_only);
  const bool only = only_mode;
  SetThreadPriority(GetCurrentThread(), only || boost ? THREAD_PRIORITY_NORMAL : THREAD_PRIORITY_BELOW_NORMAL);
  if (!only && !boost) rex::filesystem::SetBackgroundEfficiency();  // trabajo por adelantado: núcleos eficientes, frecuencia baja
  ++g_pipes.workers;
  struct Alive {
    ~Alive() { --g_pipes.workers; }
  } alive;
  auto module = [&](const shaders::Translated& t) -> plume::RenderShader* {
    {
      std::lock_guard lock(g_pipes.mutex);
      if (auto it = g_pipes.modules.find(t.hash); it != g_pipes.modules.end() && it->second) return it->second.get();
    }
    if (t.spirv.empty()) return nullptr;
    // El módulo se crea fuera del cerrojo (los demás hilos siguen); si otro lo creó a la vez, se queda el primero.
    auto m = device->createShader(t.spirv.data(), t.spirv.size() * 4, "main", plume::RenderShaderFormat::SPIRV);
    std::lock_guard lock(g_pipes.mutex);
    auto& slot = g_pipes.modules[t.hash];
    if (!slot) slot = std::move(m);
    return slot.get();
  };
  uint32_t waited = 0;
  // Lista recorrida sin éxito con este número de shaders disponibles: no se vuelve a recorrer (hasta 20 000 claves
  // con el cerrojo tomado) hasta que llegue un shader nuevo.
  uint64_t scanned_generation = ~uint64_t(0);
  while (!g_pipes.stop) {
    if (boost && !g_prep) return;
    std::array<uint64_t, kPipelineWords> kw{};
    std::shared_ptr<const shaders::Translated> vs, ps;
    bool found = false, save = false;
    const uint64_t generation = shaders::Generation();
    {
      std::lock_guard lock(g_pipes.mutex);
      if (g_pipes.pending.empty()) {
        if (boost) {
          g_prep_idle = true;
          return;
        }
        save = !only && g_pipes.built.load() && !g_pipes.saved.exchange(true);
        if (!save) return;
      }
      const bool final_pass = only && !g_pipes.preloading;   // ya no llegará ningún shader más
      const bool unchanged = !final_pass && generation == scanned_generation;
      for (size_t i = 0; !unchanged && i < g_pipes.pending.size();) {
        const auto& c = g_pipes.pending[i];
        vs = shaders::Find(c[0]);
        ps = c[1] ? shaders::Find(c[1]) : nullptr;
        if (!vs || !vs->ok || (c[1] && (!ps || !ps->ok))) {
          if (final_pass) {
            g_pipes.pending[i] = g_pipes.pending.back();
            g_pipes.pending.pop_back();
            ++g_pipes.dropped;
            continue;
          }
          ++i;
          continue;
        }
        kw = c;
        g_pipes.pending[i] = g_pipes.pending.back();
        g_pipes.pending.pop_back();
        found = true;
        break;
      }
      if (!found && final_pass) return;
      if (!found) scanned_generation = generation;
    }
    if (save) {
      SavePipelineCache(device, false);
      if (!g_pipes.preloading) shaders::DropPreloaded();
      return;
    }
    if (!found && boost) {
      // Sin nada que crear: si el pack ya está leído, lo que queda espera a shaders que solo creará el juego.
      if (!g_pipes.preloading && generation == shaders::Generation()) {
        g_prep_idle = true;
        return;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
      continue;
    }
    if (!found) {
      if (only) {  // el pack aún se está leyendo
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        continue;
      }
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
    ++g_prep_building;
    auto p = BuildPipeline(device, layout, kw.data(), vsm, psm);
    ++g_pipes.built;
    --g_prep_building;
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
      // Con la pantalla de preparación, a prioridad normal y sin EcoQoS hasta que se quite.
      bool background = !REXCVAR_GET(ac6_vk_pipelines_only) && !g_prep;
      SetThreadPriority(GetCurrentThread(), background ? THREAD_PRIORITY_BELOW_NORMAL : THREAD_PRIORITY_NORMAL);
      if (background) rex::filesystem::SetBackgroundEfficiency();
      const auto t0 = std::chrono::steady_clock::now();
      std::unordered_set<uint64_t> seen;
      for (const auto& [vs, ps] : wanted) {
        if (g_pipes.stop) break;
        if (!background && !g_prep && !REXCVAR_GET(ac6_vk_pipelines_only)) {
          background = true;
          SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
          rex::filesystem::SetBackgroundEfficiency();
        }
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
  // Durante el juego, un cuarto de los hilos del procesador (hasta 8: con 32 hilos, 8; con 16, 4; con 8, 2).
  const int n = std::clamp(int(std::thread::hardware_concurrency()) / (REXCVAR_GET(ac6_vk_pipelines_only) ? 1 : 4), 1,
                           REXCVAR_GET(ac6_vk_pipelines_only) ? 16 : 8);
  g_prep_total = uint32_t(g_pipes.pending.size());
  for (int i = 0; i < n && !g_pipes.pending.empty(); ++i)
    g_pipes.threads.emplace_back(PipelineWorker, r.device.get(), r.layout.get(), false);
}

}  // namespace ac6::vk::detail

namespace ac6::vk {
using namespace detail;

bool BeginStartupPrep() {
  if (!g_r || !g_r->layout || g_prep.exchange(true)) return false;
  g_prep_idle = false;
  {
    std::lock_guard lock(g_pipes.mutex);
    if (g_pipes.pending.empty()) {
      g_prep_idle = true;
      return true;
    }
  }
  // Todos los núcleos menos uno (para la ventana); los hilos normales siguen con los suyos.
  const int cores = std::max(1, int(std::thread::hardware_concurrency()));
  const int n = std::clamp(cores - 1 - int(g_pipes.threads.size()), 1, 15);
  for (int i = 0; i < n; ++i) g_pipes.threads.emplace_back(PipelineWorker, g_r->device.get(), g_r->layout.get(), true);
  REXLOG_WARN("AC6 VK pipelines: preparación del inicio con {} hilos extra", n);
  return true;
}

bool StartupPrepProgress(uint32_t& done, uint32_t& total) {
  done = g_pipes.built.load(std::memory_order_relaxed);
  total = std::max(g_prep_total.load(std::memory_order_relaxed), done);
  return !g_prep || (g_prep_idle && g_prep_building.load() == 0);
}

void EndStartupPrep() {
  if (!g_prep.exchange(false)) return;
  if (g_r && g_pipes.built.load()) SavePipelineCache(g_r->device.get(), false);
}

std::string DeviceIdentity() { return g_r && g_r->device ? plume::ac6DeviceIdentity(g_r->device.get()) : std::string(); }

}  // namespace ac6::vk

namespace ac6::vk::detail {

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
  // Hecho cuando el pack está leído y los hilos de pipelines han terminado (en este modo acaban solos al vaciar la
  // lista: las claves sin shader se descartan). Antes se esperaban 3 s sin pipelines nuevos: 3 s de más siempre.
  if (g_pipes.preload.joinable()) g_pipes.preload.join();
  for (auto& t : g_pipes.threads)
    if (t.joinable()) t.join();
  g_pipes.threads.clear();
  size_t left = 0;
  {
    std::lock_guard lock(g_pipes.mutex);
    left = g_pipes.pending.size() + g_pipes.dropped.load();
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

}  // namespace ac6::vk::detail
