// AC6Recomp: FSR 3.1 temporal (ver ac6_fsr.h).

#include <rex/graphics/d3d12/ac6_fsr.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <rex/cvar.h>
#include <rex/graphics/d3d12/command_processor.h>
#include <rex/logging.h>
#include <rex/ui/d3d12/d3d12_util.h>
#include <rex/ui/presenter.h>

#if defined(REX_AC6_FSR3)
#include <ffx_api/dx12/ffx_api_dx12.h>
#include <ffx_api/ffx_api.h>
#include <ffx_api/ffx_framegeneration.h>
#include <ffx_api/ffx_upscale.h>
#endif
#if defined(REX_AC6_DLSS)
#include <nvsdk_ngx_helpers.h>
#include <nvsdk_ngx_helpers_d3d.h>
#endif
#if defined(REX_AC6_XESS)
#include <xess/xess_d3d12.h>
#endif
#include <rex/filesystem.h>
#include <rex/graphics/d3d12/nis_config.h>

REXCVAR_DECLARE(std::string, present_effect);

REXCVAR_DEFINE_STRING(ac6_fsr3_output, "", "GPU",
                      "AC6Recomp (pruebas): tamaño de salida de FSR 3.1 forzado, p. ej. "
                      "1920x1080 (vacío = tamaño de la ventana)");
REXCVAR_DEFINE_DOUBLE(ac6_fsr3_near_static, 40.0, "GPU",
                      "AC6Recomp: distancia bajo la cual los píxeles se tratan como unidos a la "
                      "cámara (el avión propio) y no se reproyectan");
REXCVAR_DEFINE_DOUBLE(ac6_fsr3_static_distance, 100.0, "GPU",
                      "AC6Recomp: distancia mínima de un objeto para usarlo como referencia de "
                      "la cámara");
REXCVAR_DEFINE_DOUBLE(ac6_fsr3_sharpness, 0.5, "GPU",
                      "AC6Recomp: nitidez adicional de FSR 3.1 (0 = ninguna, 1 = máxima)");
REXCVAR_DEFINE_DOUBLE(ac6_nis_sharpness, 0.5, "GPU",
                      "AC6Recomp: nitidez de NVIDIA Image Scaling (0 = ninguna, 1 = máxima)");
REXCVAR_DEFINE_DOUBLE(ac6_upscale_jitter_scale, 1.0, "GPU",
                      "AC6Recomp (pruebas): factor del jitter que se declara a DLSS y XeSS");
REXCVAR_DEFINE_BOOL(ac6_fsr_prehud, true, "GPU",
                    "AC6Recomp: reescala la escena sin la interfaz, que se dibuja aparte");
REXCVAR_DEFINE_BOOL(ac6_fsr_objects, true, "GPU",
                    "AC6Recomp: vectores de movimiento de cada objeto al reescalar");
REXCVAR_DEFINE_BOOL(ac6_frame_generation, false, "GPU",
                    "AC6Recomp: genera con AMD FSR 3 un cuadro intermedio entre cada dos del juego, en vuelo, "
                    "con FSR 3.1.6, DLSS o XeSS");
REXCVAR_DEFINE_BOOL(ac6_frame_generation_only, false, "GPU",
                    "AC6Recomp (pruebas): presenta solo los cuadros generados");
REXCVAR_DEFINE_BOOL(ac6_fsr3_log, false, "GPU",
                    "AC6Recomp: registra el estado de FSR 3.1 cada 5 s");
REXCVAR_DEFINE_BOOL(ac6_fsr_cinematics, true, "GPU",
                    "AC6Recomp: en las cinemáticas del motor, movimiento por objeto aunque no haya "
                    "referencia lejana de cámara, sin la zona quieta del avión propio y reinicio en "
                    "los cortes de plano (quita los fantasmas)");

// Cinemática del motor en curso (src/render_hooks.cpp).
namespace ac6 {
bool CinematicPlaying();
}

namespace rex::graphics {

namespace d3d12 {
namespace shaders {
#include "../shaders/bytecode/d3d12_5_1/ac6_fsr_color_cs.h"
#include "../shaders/bytecode/d3d12_5_1/ac6_fsr_compose_cs.h"
#include "../shaders/bytecode/d3d12_5_1/ac6_fsr_depth_cs.h"
#include "../shaders/bytecode/d3d12_5_1/ac6_fsr_depth_ms_cs.h"
#include "../shaders/bytecode/d3d12_5_1/ac6_fsr_motion_cs.h"
#include "../shaders/bytecode/d3d12_5_1/ac6_nis_cs.h"
}  // namespace shaders
}  // namespace d3d12

namespace {

struct Mat4 {
  double m[4][4];
};

bool Invert(const Mat4& in, Mat4& out) {
  double a[4][8];
  for (int r = 0; r < 4; ++r) {
    for (int c = 0; c < 4; ++c) {
      a[r][c] = in.m[r][c];
      a[r][c + 4] = r == c ? 1.0 : 0.0;
    }
  }
  for (int c = 0; c < 4; ++c) {
    int p = c;
    for (int r = c + 1; r < 4; ++r) {
      if (std::abs(a[r][c]) > std::abs(a[p][c])) p = r;
    }
    if (std::abs(a[p][c]) < 1e-30) return false;
    if (p != c) {
      for (int k = 0; k < 8; ++k) std::swap(a[p][k], a[c][k]);
    }
    double inv = 1.0 / a[c][c];
    for (int k = 0; k < 8; ++k) a[c][k] *= inv;
    for (int r = 0; r < 4; ++r) {
      if (r == c) continue;
      double f = a[r][c];
      if (f == 0.0) continue;
      for (int k = 0; k < 8; ++k) a[r][k] -= f * a[c][k];
    }
  }
  for (int r = 0; r < 4; ++r) {
    for (int c = 0; c < 4; ++c) out.m[r][c] = a[r][c + 4];
  }
  return true;
}

Mat4 Mul(const Mat4& a, const Mat4& b) {
  Mat4 o{};
  for (int r = 0; r < 4; ++r) {
    for (int c = 0; c < 4; ++c) {
      double s = 0.0;
      for (int k = 0; k < 4; ++k) s += a.m[r][k] * b.m[k][c];
      o.m[r][c] = s;
    }
  }
  return o;
}

Mat4 Identity() {
  Mat4 o{};
  for (int i = 0; i < 4; ++i) o.m[i][i] = 1.0;
  return o;
}

// Proyecta un punto de clip (vector fila) con R y devuelve el NDC anterior.
bool Reproject(const Mat4& r, double x, double y, double z, double& ox, double& oy) {
  double v[4] = {x, y, z, 1.0};
  double o[4] = {};
  for (int c = 0; c < 4; ++c) {
    for (int k = 0; k < 4; ++k) o[c] += v[k] * r.m[k][c];
  }
  if (o[3] <= 1e-9) return false;
  ox = o[0] / o[3];
  oy = o[1] / o[3];
  return true;
}

double Halton(uint32_t index, uint32_t base) {
  double f = 1.0, r = 0.0;
  while (index > 0) {
    f /= base;
    r += f * (index % base);
    index /= base;
  }
  return r;
}

struct State {
  // Draws registrados (clave → matriz) del cuadro actual y del anterior.
  std::unordered_map<uint64_t, Mat4> draws_cur, draws_prev;
  // Jitter.
  uint32_t jitter_index = 0;
  uint32_t jitter_phases = 8;
  float jitter_x = 0.0f, jitter_y = 0.0f;  // píxeles host
  bool jitter_on = false;
  // Estadística para el registro.
  uint32_t log_candidates = 0, log_inliers = 0, log_frames = 0, log_resets = 0,
           log_depth = 0, log_prehud = 0;
  std::chrono::steady_clock::time_point last_frame{}, last_log{};
};
State g_state;
std::atomic<bool> g_active{false};
std::atomic<bool> g_active_checked{false};
std::atomic<bool> g_accumulating{false};  // FSR acumuló el último cuadro
std::atomic<uint32_t> g_phases{8};
// Movimiento por objeto.
std::mutex g_dynamic_mutex;
std::shared_ptr<const std::unordered_set<uint64_t>> g_dynamic;
std::vector<std::pair<uint64_t, std::array<float, 16>>> g_all_cur, g_all_prev, g_objects;
std::unordered_map<uint64_t, uint32_t> g_dynamic_age;  // clave -> cuadros que le quedan

}  // namespace

namespace ac6fsr {

namespace {
// Reescalador elegido (present_effect), fijo durante la ejecución.
enum class Mode { kNone, kFsr3, kDlss, kXess, kNis };
Mode Selected() {
  static const Mode mode = [] {
    const std::string e = REXCVAR_GET(present_effect);
    return e == "fsr3" ? Mode::kFsr3 : e == "dlss" ? Mode::kDlss : e == "xess" ? Mode::kXess
           : e == "nis" ? Mode::kNis : Mode::kNone;
  }();
  return mode;
}
}  // namespace

bool Active() {
  if (!g_active_checked.load(std::memory_order_acquire)) {
#if defined(REX_AC6_FSR3)
    g_active.store(Selected() == Mode::kFsr3 ||
                       Selected() == Mode::kDlss || Selected() == Mode::kXess,
                   std::memory_order_relaxed);
#endif
    g_active_checked.store(true, std::memory_order_release);
  }
  return g_active.load(std::memory_order_relaxed);
}

void RecordDraw(uint64_t key, const float* rows16) {
  Mat4 m;
  for (int r = 0; r < 4; ++r) {
    for (int c = 0; c < 4; ++c) m.m[r][c] = rows16[r * 4 + c];
  }
  g_state.draws_cur[key] = m;
}

bool PrehudEnabled() { return REXCVAR_GET(ac6_fsr_prehud); }

std::shared_ptr<const std::unordered_set<uint64_t>> DynamicKeys() {
  std::lock_guard lock(g_dynamic_mutex);
  return g_dynamic;
}

bool GetJitter(float& x_pixels, float& y_pixels) {
  if (!g_state.jitter_on) return false;
  x_pixels = g_state.jitter_x;
  y_pixels = g_state.jitter_y;
  return true;
}

bool NextExternalJitter(float& x_pixels, float& y_pixels) {
  static uint32_t index = 0;
  if (!Active() || !g_accumulating.load(std::memory_order_relaxed)) return false;
  index = (index + 1) % g_phases.load(std::memory_order_relaxed);
  x_pixels = float(Halton(index + 1, 2) - 0.5);
  y_pixels = float(Halton(index + 1, 3) - 0.5);
  return true;
}

}  // namespace ac6fsr

namespace d3d12::ac6fsr {
namespace {

struct External {
  bool valid = false;
  ID3D12Resource* depth = nullptr;
  ID3D12Resource* prehud = nullptr;
  ID3D12Resource* hud = nullptr;
  ID3D12Resource* ids = nullptr;
  float jitter_x = 0.0f, jitter_y = 0.0f;
};
External g_ext;

struct Gpu {
  bool init_tried = false, ok = false;
  Microsoft::WRL::ComPtr<ID3D12RootSignature> root;
  Microsoft::WRL::ComPtr<ID3D12PipelineState> pso_depth, pso_depth_ms, pso_color, pso_motion, pso_nis,
      pso_compose;
  // Texturas a resolución de render.
  Microsoft::WRL::ComPtr<ID3D12Resource> depth, mv, mask, color, prehud[2];
  Microsoft::WRL::ComPtr<ID3D12Resource> upscaled, composed, generated, presented, matrices;  // a tamaño de salida; objetos
  D3D12_RESOURCE_STATES upscaled_state{}, composed_state{}, generated_state{}, presented_state{};
  uint8_t* matrices_map = nullptr;
  D3D12_RESOURCE_STATES depth_state{}, mv_state{}, mask_state{}, color_state{},
      prehud_state[2]{};
  uint32_t width = 0, height = 0;
  DXGI_FORMAT color_format = DXGI_FORMAT_UNKNOWN;
  uint32_t prehud_dest[2] = {}, prehud_next = 0;
  uint64_t prehud_frame[2] = {};
  uint64_t frame = 1, depth_frame = 0;
#if defined(REX_AC6_FSR3)
  ffxContext context = nullptr;
  ffxContext fg_context = nullptr;
  uint32_t fg_rw = 0, fg_rh = 0, fg_ow = 0, fg_oh = 0;
  uint64_t fg_frame = 0;
  bool fg_failed = false;
#endif
  uint32_t ctx_rw = 0, ctx_rh = 0, ctx_ow = 0, ctx_oh = 0;
  bool dispatched = false;  // FSR acumuló este cuadro sin reinicio (el jitter solo sigue si lo hay)
  // Parámetros del FSR grabado (válidos hasta que se reproduce la lista diferida).
  bool reset_next = true;
};
Gpu g;

enum RootParam : UINT {
  kConstants,
  kSrv0,
  kSrv1,
  kSrv2,
  kUav0,
  kUav1,
  kSrv3,
  kMatrices,
  kRootCount,
};
constexpr UINT kConstantDwords = 28;
// Objetos con matriz propia por cuadro (en las cinemáticas se mueven 300-450 draws a la vez).
constexpr uint32_t kMaxObjects = 1023, kMatrixFrames = 8;

bool InitGpu(D3D12CommandProcessor& cp) {
  if (g.init_tried) return g.ok;
  g.init_tried = true;
  const ui::d3d12::D3D12Provider& provider = cp.GetD3D12Provider();
  ID3D12Device* device = provider.GetDevice();
  D3D12_DESCRIPTOR_RANGE ranges[6] = {};
  for (UINT i = 0; i < 6; ++i) {
    ranges[i].RangeType =
        i < 3 || i == 5 ? D3D12_DESCRIPTOR_RANGE_TYPE_SRV : D3D12_DESCRIPTOR_RANGE_TYPE_UAV;
    ranges[i].NumDescriptors = 1;
    ranges[i].BaseShaderRegister = i < 3 ? i : i == 5 ? 3 : i - 3;
    ranges[i].RegisterSpace = 0;
    ranges[i].OffsetInDescriptorsFromTableStart = 0;
  }
  D3D12_ROOT_PARAMETER params[kRootCount] = {};
  params[kConstants].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
  params[kConstants].Constants.ShaderRegister = 0;
  params[kConstants].Constants.Num32BitValues = kConstantDwords;
  params[kConstants].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
  params[kMatrices].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
  params[kMatrices].Descriptor.ShaderRegister = 4;
  params[kMatrices].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
  for (UINT i = 0; i < 6; ++i) {
    D3D12_ROOT_PARAMETER& p = params[kSrv0 + i];
    p.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    p.DescriptorTable.NumDescriptorRanges = 1;
    p.DescriptorTable.pDescriptorRanges = &ranges[i];
    p.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
  }
  D3D12_ROOT_SIGNATURE_DESC desc = {};
  desc.NumParameters = kRootCount;
  desc.pParameters = params;
  D3D12_STATIC_SAMPLER_DESC sampler = {};  // NIS
  sampler.Filter = D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
  sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
  sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
  sampler.MaxLOD = D3D12_FLOAT32_MAX;
  sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
  desc.NumStaticSamplers = 1;
  desc.pStaticSamplers = &sampler;
  *g.root.ReleaseAndGetAddressOf() = ui::d3d12::util::CreateRootSignature(provider, desc);
  if (!g.root) {
    REXLOG_ERROR("AC6 FSR 3.1: no se pudo crear la firma raíz");
    return false;
  }
  auto make = [&](const void* code, size_t size) {
    return ui::d3d12::util::CreateComputePipeline(device, code, size, g.root.Get());
  };
  *g.pso_depth.ReleaseAndGetAddressOf() =
      make(shaders::ac6_fsr_depth_cs, sizeof(shaders::ac6_fsr_depth_cs));
  *g.pso_depth_ms.ReleaseAndGetAddressOf() =
      make(shaders::ac6_fsr_depth_ms_cs, sizeof(shaders::ac6_fsr_depth_ms_cs));
  *g.pso_color.ReleaseAndGetAddressOf() =
      make(shaders::ac6_fsr_color_cs, sizeof(shaders::ac6_fsr_color_cs));
  *g.pso_motion.ReleaseAndGetAddressOf() =
      make(shaders::ac6_fsr_motion_cs, sizeof(shaders::ac6_fsr_motion_cs));
  *g.pso_nis.ReleaseAndGetAddressOf() = make(shaders::ac6_nis_cs, sizeof(shaders::ac6_nis_cs));
  *g.pso_compose.ReleaseAndGetAddressOf() =
      make(shaders::ac6_fsr_compose_cs, sizeof(shaders::ac6_fsr_compose_cs));
  D3D12_HEAP_PROPERTIES upload = {};
  upload.Type = D3D12_HEAP_TYPE_UPLOAD;
  D3D12_RESOURCE_DESC buffer = {};
  buffer.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
  buffer.Width = uint64_t(kMaxObjects + 1) * 64 * kMatrixFrames;
  buffer.Height = buffer.DepthOrArraySize = buffer.MipLevels = 1;
  buffer.SampleDesc.Count = 1;
  buffer.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
  if (FAILED(device->CreateCommittedResource(&upload, D3D12_HEAP_FLAG_NONE, &buffer,
                                             D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
                                             IID_PPV_ARGS(&g.matrices))) ||
      FAILED(g.matrices->Map(0, nullptr, reinterpret_cast<void**>(&g.matrices_map))))
    return false;
  g.ok = g.pso_compose && g.pso_nis && g.pso_depth && g.pso_depth_ms && g.pso_color && g.pso_motion;
  if (!g.ok) REXLOG_ERROR("AC6 FSR 3.1: no se pudieron crear los pipelines");
  return g.ok;
}

bool MakeTexture(D3D12CommandProcessor& cp, uint32_t w, uint32_t h, DXGI_FORMAT format,
                 Microsoft::WRL::ComPtr<ID3D12Resource>& out, D3D12_RESOURCE_STATES& state) {
  const ui::d3d12::D3D12Provider& provider = cp.GetD3D12Provider();
  D3D12_RESOURCE_DESC d = {};
  d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
  d.Width = w;
  d.Height = h;
  d.DepthOrArraySize = 1;
  d.MipLevels = 1;
  d.Format = format;
  d.SampleDesc.Count = 1;
  d.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
  state = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
  if (out) cp.ReleaseResourceLater(out.Get());
  out.Reset();
  return SUCCEEDED(provider.GetDevice()->CreateCommittedResource(
      &ui::d3d12::util::kHeapPropertiesDefault, provider.GetHeapFlagCreateNotZeroed(), &d,
      state, nullptr, IID_PPV_ARGS(&out)));
}

// Asegura las texturas de render (profundidad, vectores, máscara, HUD).
bool EnsureRenderTextures(D3D12CommandProcessor& cp, uint32_t w, uint32_t h) {
  if (g.width == w && g.height == h && g.depth) return true;
  bool ok = MakeTexture(cp, w, h, DXGI_FORMAT_R32_FLOAT, g.depth, g.depth_state) &&
            MakeTexture(cp, w, h, DXGI_FORMAT_R16G16_FLOAT, g.mv, g.mv_state) &&
            MakeTexture(cp, w, h, DXGI_FORMAT_R8_UNORM, g.mask, g.mask_state) &&
            MakeTexture(cp, w, h, DXGI_FORMAT_R8G8B8A8_UNORM, g.prehud[0], g.prehud_state[0]) &&
            MakeTexture(cp, w, h, DXGI_FORMAT_R8G8B8A8_UNORM, g.prehud[1], g.prehud_state[1]);
  g.width = ok ? w : 0;
  g.height = ok ? h : 0;
  g.depth_frame = 0;
  g.prehud_frame[0] = g.prehud_frame[1] = 0;
  g.reset_next = true;
  if (!ok) REXLOG_ERROR("AC6 FSR 3.1: no se pudieron crear las texturas {}x{}", w, h);
  return ok;
}

void Transition(D3D12CommandProcessor& cp, ID3D12Resource* r, D3D12_RESOURCE_STATES& state,
                D3D12_RESOURCE_STATES to) {
  cp.PushTransitionBarrier(r, state, to);
  state = to;
}

void SetConstants(D3D12CommandProcessor& cp, const uint32_t* c) {
  cp.GetDeferredCommandList().D3DSetComputeRoot32BitConstants(kConstants, kConstantDwords, c,
                                                                0);
}

// Copia con los shaders de copia (t0 → u0).
bool RunCopy(D3D12CommandProcessor& cp, ID3D12PipelineState* pso,
             D3D12_CPU_DESCRIPTOR_HANDLE src_cpu, const D3D12_SHADER_RESOURCE_VIEW_DESC* src_desc,
             ID3D12Resource* src_res, ID3D12Resource* dst, DXGI_FORMAT dst_format,
             uint32_t sx, uint32_t sy, uint32_t dx, uint32_t dy, uint32_t w, uint32_t h) {
  ui::d3d12::util::DescriptorCpuGpuHandlePair d[2];
  if (!cp.RequestOneUseSingleViewDescriptors(2, d)) return false;
  ID3D12Device* device = cp.GetD3D12Provider().GetDevice();
  if (src_desc) {
    device->CreateShaderResourceView(src_res, src_desc, d[0].first);
  } else {
    device->CopyDescriptorsSimple(1, d[0].first, src_cpu,
                                  D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
  }
  D3D12_UNORDERED_ACCESS_VIEW_DESC uav = {};
  uav.Format = dst_format;
  uav.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
  device->CreateUnorderedAccessView(dst, nullptr, &uav, d[1].first);
  DeferredCommandList& cl = cp.GetDeferredCommandList();
  cp.SetExternalPipeline(pso);
  cl.D3DSetComputeRootSignature(g.root.Get());
  uint32_t c[kConstantDwords] = {};
  c[20] = w;
  c[21] = h;
  c[24] = sx;
  c[25] = sy;
  c[26] = dx;
  c[27] = dy;
  SetConstants(cp, c);
  cl.D3DSetComputeRootDescriptorTable(kSrv0, d[0].second);
  cl.D3DSetComputeRootDescriptorTable(kUav0, d[1].second);
  cp.SubmitBarriers();
  cl.D3DDispatch((w + 7) / 8, (h + 7) / 8, 1);
  return true;
}

}  // namespace

void CaptureDepth(D3D12CommandProcessor& cp, D3D12_CPU_DESCRIPTOR_HANDLE rt_srv, bool msaa,
                  uint32_t src_x, uint32_t src_y, uint32_t dst_x, uint32_t dst_y,
                  uint32_t width, uint32_t height, uint32_t full_width, uint32_t full_height) {
  static int warned = 0;
  auto why = [&](int bit, const char* reason) {
    if (!(warned & bit)) {
      warned |= bit;
      REXLOG_WARN("AC6 FSR 3.1: profundidad descartada ({}): {}x{} en ({},{}) -> ({},{}), "
                  "texturas {}x{}, msaa {}",
                  reason, width, height, src_x, src_y, dst_x, dst_y, g.width, g.height, msaa);
    }
  };
  if (!rex::graphics::ac6fsr::Active() || !InitGpu(cp)) return why(1, "inactivo");
  (void)full_width;
  (void)full_height;
  if (!g.depth) return why(2, "sin textura");  // tamaños fijados por el último Dispatch
  if (dst_x + width > g.width || dst_y + height > g.height) return why(4, "tamaño");
  Transition(cp, g.depth.Get(), g.depth_state, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
  if (RunCopy(cp, msaa ? g.pso_depth_ms.Get() : g.pso_depth.Get(), rt_srv, nullptr, nullptr,
              g.depth.Get(), DXGI_FORMAT_R32_FLOAT, src_x, src_y, dst_x, dst_y, width, height)) {
    g.depth_frame = g.frame;
    ++g_state.log_depth;
  } else {
    why(8, "copia");
  }
  Transition(cp, g.depth.Get(), g.depth_state, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
}

void CaptureColor(D3D12CommandProcessor& cp, ID3D12Resource* rt, uint32_t dest_base,
                  uint32_t width, uint32_t height) {
  if (!rex::graphics::ac6fsr::Active() || !InitGpu(cp)) return;
  if (!g.depth || width != g.width || height != g.height) return;
  const DXGI_FORMAT f = rt->GetDesc().Format;
  if (f != DXGI_FORMAT_R8G8B8A8_UNORM && f != DXGI_FORMAT_R8G8B8A8_TYPELESS) return;
  const uint32_t slot = g.prehud_next;
  Transition(cp, g.prehud[slot].Get(), g.prehud_state[slot],
             D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
  D3D12_SHADER_RESOURCE_VIEW_DESC srv = {};
  srv.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
  srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
  srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
  srv.Texture2D.MipLevels = 1;
  if (RunCopy(cp, g.pso_color.Get(), {}, &srv, rt, g.prehud[slot].Get(),
              DXGI_FORMAT_R8G8B8A8_UNORM, 0, 0, 0, 0, width, height)) {
    g.prehud_dest[slot] = dest_base;
    g.prehud_frame[slot] = g.frame;
    g.prehud_next = slot ^ 1;
  }
  Transition(cp, g.prehud[slot].Get(), g.prehud_state[slot],
             D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
}

bool PlanOutput(uint32_t render_width, uint32_t render_height, uint32_t& output_width,
                uint32_t& output_height) {
  const bool nis = rex::graphics::ac6fsr::Selected() == rex::graphics::ac6fsr::Mode::kNis;
  if ((!rex::graphics::ac6fsr::Active() && !nis) || !render_width || !render_height) return false;
  uint32_t sw = 0, sh = 0;
  const std::string forced = REXCVAR_GET(ac6_fsr3_output);
  if (!forced.empty()) {
    unsigned fw = 0, fh = 0;
    if (std::sscanf(forced.c_str(), "%ux%u", &fw, &fh) == 2) {
      sw = fw;
      sh = fh;
    }
  }
  if (!sw || !sh) {
    if (!rex::ui::GetPresentSurfaceSize(&sw, &sh) || !sw || !sh) return false;
  }
  // Conserva la proporción de la imagen del juego dentro de la ventana.
  uint64_t w = uint64_t(sh) * render_width / render_height;
  uint64_t h = sh;
  if (w > sw) {
    w = sw;
    h = uint64_t(sw) * render_height / render_width;
  }
  if (nis && (w > render_width * 2ull || h > render_height * 2ull)) {  // NIS amplía hasta 2x
    w = render_width * 2ull;
    h = render_height * 2ull;
  }
  if (w <= render_width || h <= render_height) {  // nada que ampliar: antialiasing temporal nativo
    w = render_width;
    h = render_height;
  }
  output_width = uint32_t(w);
  output_height = uint32_t(h);
  return true;
}

ID3D12Resource* ColorTarget(D3D12CommandProcessor& cp, uint32_t width, uint32_t height,
                            DXGI_FORMAT format) {
  if (!InitGpu(cp)) return nullptr;
  if (!g.color || g.color_format != format || g.color->GetDesc().Width != width ||
      g.color->GetDesc().Height != height) {
    if (!MakeTexture(cp, width, height, format, g.color, g.color_state)) return nullptr;
    g.color_format = format;
  }
  return g.color.Get();
}

D3D12_RESOURCE_STATES ColorTargetInitialState() { return g.color_state; }

namespace {

#if defined(REX_AC6_FSR3)
// La DLL de FSR 3.1.6 (cargador y reescalador del SDK 2.4 de AMD) se carga al usarla; sin ella, la 3.1.4.
struct FfxApi {
  decltype(&ffxCreateContext) create = nullptr;
  decltype(&ffxDestroyContext) destroy = nullptr;
  decltype(&ffxQuery) query = nullptr;
  decltype(&ffxDispatch) dispatch = nullptr;
  uint64_t version = 0;  // 3.1.x más reciente del proveedor
};
FfxApi& Ffx(ID3D12Device* device) {
  static FfxApi api = [device] {
    FfxApi a;
    const HMODULE dll =
        LoadLibraryExW((rex::filesystem::GetExecutableFolder() / "amd_fidelityfx_loader_dx12.dll").c_str(), nullptr,
                       LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    if (dll) {
      a.create = reinterpret_cast<decltype(a.create)>(GetProcAddress(dll, "ffxCreateContext"));
      a.destroy = reinterpret_cast<decltype(a.destroy)>(GetProcAddress(dll, "ffxDestroyContext"));
      a.query = reinterpret_cast<decltype(a.query)>(GetProcAddress(dll, "ffxQuery"));
      a.dispatch = reinterpret_cast<decltype(a.dispatch)>(GetProcAddress(dll, "ffxDispatch"));
      if (a.create && a.destroy && a.query && a.dispatch) {
        ffxQueryDescGetVersions q = {};
        q.header.type = FFX_API_QUERY_DESC_TYPE_GET_VERSIONS;
        q.createDescType = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE;
        q.device = device;
        uint64_t count = 0;
        q.outputCount = &count;
        a.query(nullptr, &q.header);
        std::vector<uint64_t> ids(count);
        std::vector<const char*> names(count);
        q.versionIds = ids.data();
        q.versionNames = names.data();
        if (count && a.query(nullptr, &q.header) == FFX_API_RETURN_OK) {
          std::string best;
          for (uint64_t i = 0; i < count; ++i) {
            if (!names[i]) continue;
            const std::string name = names[i];
            REXLOG_WARN("AC6 FSR: versión disponible {}", name);
            // Solo FSR 3.x: FSR 4 exige otra tarjeta y otros datos.
            if (name.rfind("3.", 0) == 0 && name > best) {
              best = name;
              a.version = ids[i];
            }
          }
        }
        if (a.version) return a;
      }
      REXLOG_ERROR("AC6 FSR: el cargador no ofrece FSR 3.1; se usa la DLL 3.1.4");
    } else {
      REXLOG_ERROR("AC6 FSR: falta amd_fidelityfx_loader_dx12.dll; se usa la DLL 3.1.4");
    }
    a = FfxApi{&ffxCreateContext, &ffxDestroyContext, &ffxQuery, &ffxDispatch, 0};
    return a;
  }();
  return api;
}

struct PendingDispatch {
  ffxDispatchDescUpscale desc;
  ffxDispatchDescFrameGenerationPrepare prepare;
  ffxDispatchDescFrameGeneration generate;
  // Lo último que se dio a reescalar, para la generación de cuadros.
  ID3D12Resource* depth = nullptr;
  uint32_t rw = 0, rh = 0;
  float jx = 0.0f, jy = 0.0f, dt = 16.67f, fov = 0.66f;
  bool reset = true;
};
PendingDispatch g_pending;

void RunFfx(ID3D12GraphicsCommandList* command_list, void*) {
  g_pending.desc.commandList = command_list;
  ffxReturnCode_t rc = Ffx(nullptr).dispatch(&g.context, &g_pending.desc.header);
  if (rc != FFX_API_RETURN_OK) {
    static bool logged = false;
    if (!logged) {
      logged = true;
      REXLOG_ERROR("AC6 FSR 3.1: ffxDispatch falló ({})", uint32_t(rc));
    }
  }
}

bool EnsureContext(D3D12CommandProcessor& cp, uint32_t rw, uint32_t rh, uint32_t ow,
                   uint32_t oh) {
  if (g.context && g.ctx_rw == rw && g.ctx_rh == rh && g.ctx_ow == ow && g.ctx_oh == oh) {
    return true;
  }
  if (g.context) {
    // Cambio de tamaño (raro): espera a la GPU antes de destruir el contexto.
    cp.Ac6AwaitGpuIdle();
    Ffx(nullptr).destroy(&g.context, nullptr);
    g.context = nullptr;
  }
  ffxCreateContextDescUpscale create = {};
  create.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE;
  create.flags = FFX_UPSCALE_ENABLE_DEPTH_INVERTED | FFX_UPSCALE_ENABLE_DEPTH_INFINITE |
                 FFX_UPSCALE_ENABLE_NON_LINEAR_COLORSPACE;
  create.maxRenderSize = {rw, rh};
  create.maxUpscaleSize = {ow, oh};
  ffxCreateBackendDX12Desc backend = {};
  backend.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_DX12;
  backend.device = cp.GetD3D12Provider().GetDevice();
  create.header.pNext = &backend.header;
  FfxApi& ffx = Ffx(backend.device);
  ffxOverrideVersion override_version = {};
  if (ffx.version) {
    override_version.header.type = FFX_API_DESC_TYPE_OVERRIDE_VERSION;
    override_version.versionId = ffx.version;
    backend.header.pNext = &override_version.header;
  }
  ffxReturnCode_t rc = ffx.create(&g.context, &create.header, nullptr);
  if (rc != FFX_API_RETURN_OK) {
    REXLOG_ERROR("AC6 FSR 3.1: no se pudo crear el contexto ({}) {}x{} -> {}x{}", uint32_t(rc),
                 rw, rh, ow, oh);
    g.context = nullptr;
    return false;
  }
  ffxQueryGetProviderVersion version = {};
  version.header.type = FFX_API_QUERY_DESC_TYPE_GET_PROVIDER_VERSION;
  if (ffx.query(&g.context, &version.header) == FFX_API_RETURN_OK && version.versionName) {
    REXLOG_ERROR("AC6 reescalado activo: FSR {} {}x{} -> {}x{}", version.versionName, rw, rh, ow, oh);
  }
  g.ctx_rw = rw;
  g.ctx_rh = rh;
  g.ctx_ow = ow;
  g.ctx_oh = oh;
  g.reset_next = true;
  return true;
}
#endif

// DLSS y XeSS. Si el elegido no está disponible en esta PC, se usa FSR 3.1.
enum class Temporal { kUnset, kFsr3, kDlss, kXess };
Temporal g_temporal = Temporal::kUnset;

#if defined(REX_AC6_DLSS)
struct Dlss {
  bool ready = false;
  NVSDK_NGX_Parameter* params = nullptr;
  NVSDK_NGX_Handle* handle = nullptr;
  uint32_t rw = 0, rh = 0, ow = 0, oh = 0;
  bool create = false;
  NVSDK_NGX_D3D12_DLSS_Eval_Params eval{};
};
Dlss g_dlss;

bool InitDlss(ID3D12Device* device) {
  const std::wstring data = (rex::filesystem::GetExecutableFolder() / "cache").wstring();
  std::error_code ec;
  std::filesystem::create_directories(data, ec);
  NVSDK_NGX_Result r = NVSDK_NGX_D3D12_Init_with_ProjectID(
      "6f1d3b0e-7c52-4b8e-9a64-0ac6f1e5d201", NVSDK_NGX_ENGINE_TYPE_CUSTOM, "1.0", data.c_str(), device);
  if (NVSDK_NGX_FAILED(r)) {
    REXLOG_ERROR("AC6 DLSS: NGX no disponible (0x{:08X})", uint32_t(r));
    return false;
  }
  r = NVSDK_NGX_D3D12_GetCapabilityParameters(&g_dlss.params);
  int available = 0;
  if (NVSDK_NGX_FAILED(r) ||
      NVSDK_NGX_FAILED(g_dlss.params->Get(NVSDK_NGX_Parameter_SuperSampling_Available, &available)) ||
      !available) {
    REXLOG_ERROR("AC6 DLSS: esta tarjeta o controlador no lo admite (0x{:08X})", uint32_t(r));
    return false;
  }
  g_dlss.ready = true;
  return true;
}

NVSDK_NGX_PerfQuality_Value DlssQuality(double ratio) {
  return ratio < 1.05  ? NVSDK_NGX_PerfQuality_Value_DLAA
         : ratio < 1.6 ? NVSDK_NGX_PerfQuality_Value_MaxQuality
         : ratio < 1.85 ? NVSDK_NGX_PerfQuality_Value_Balanced
         : ratio < 2.5 ? NVSDK_NGX_PerfQuality_Value_MaxPerf
                       : NVSDK_NGX_PerfQuality_Value_UltraPerformance;
}

void RunDlss(ID3D12GraphicsCommandList* list, void*) {
  if (g_dlss.create) {
    g_dlss.create = false;
    NVSDK_NGX_DLSS_Create_Params c{};
    c.Feature.InWidth = g_dlss.rw;
    c.Feature.InHeight = g_dlss.rh;
    c.Feature.InTargetWidth = g_dlss.ow;
    c.Feature.InTargetHeight = g_dlss.oh;
    c.Feature.InPerfQualityValue = DlssQuality(double(g_dlss.oh) / g_dlss.rh);
    c.InFeatureCreateFlags = NVSDK_NGX_DLSS_Feature_Flags_MVLowRes | NVSDK_NGX_DLSS_Feature_Flags_DepthInverted;
    const NVSDK_NGX_Result r = NGX_D3D12_CREATE_DLSS_EXT(list, 1, 1, &g_dlss.handle, g_dlss.params, &c);
    if (NVSDK_NGX_FAILED(r)) {
      g_dlss.handle = nullptr;
      REXLOG_ERROR("AC6 DLSS: no se pudo crear {}x{} -> {}x{} (0x{:08X})", g_dlss.rw, g_dlss.rh, g_dlss.ow,
                   g_dlss.oh, uint32_t(r));
    } else {
      REXLOG_ERROR("AC6 reescalado activo: DLSS {}x{} -> {}x{}", g_dlss.rw, g_dlss.rh, g_dlss.ow, g_dlss.oh);
    }
  }
  NVSDK_NGX_Result r = NVSDK_NGX_Result_Fail;
  if (g_dlss.handle) r = NGX_D3D12_EVALUATE_DLSS_EXT(list, g_dlss.handle, g_dlss.params, &g_dlss.eval);
  if (NVSDK_NGX_FAILED(r)) {
    g_dlss.ready = false;  // desde el próximo cuadro, FSR 3.1
    REXLOG_ERROR("AC6 DLSS: fallo al reescalar (0x{:08X}); se usa FSR 3.1", uint32_t(r));
  }
}

bool EnsureDlss(D3D12CommandProcessor& cp, uint32_t rw, uint32_t rh, uint32_t ow, uint32_t oh) {
  if (!g_dlss.ready) return false;
  if (g_dlss.rw == rw && g_dlss.rh == rh && g_dlss.ow == ow && g_dlss.oh == oh) return true;
  if (g_dlss.handle) {
    cp.Ac6AwaitGpuIdle();
    NVSDK_NGX_D3D12_ReleaseFeature(g_dlss.handle);
    g_dlss.handle = nullptr;
  }
  g_dlss.rw = rw;
  g_dlss.rh = rh;
  g_dlss.ow = ow;
  g_dlss.oh = oh;
  g_dlss.create = true;
  g.reset_next = true;
  g.ctx_rw = rw;  // fases del jitter
  g.ctx_ow = ow;
  return true;
}
#endif

#if defined(REX_AC6_XESS)
struct Xess {
  bool ready = false;
  decltype(&xessD3D12CreateContext) create = nullptr;
  decltype(&xessD3D12Init) init = nullptr;
  decltype(&xessD3D12Execute) execute = nullptr;
  decltype(&xessSetVelocityScale) velocity = nullptr;
  xess_context_handle_t context = nullptr;
  uint32_t rw = 0, rh = 0, ow = 0, oh = 0;
  xess_d3d12_execute_params_t eval{};
};
Xess g_xess;

bool InitXess(ID3D12Device* device) {
  const HMODULE dll = LoadLibraryExW((rex::filesystem::GetExecutableFolder() / "libxess.dll").c_str(), nullptr,
                                     LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
  if (!dll) {
    REXLOG_ERROR("AC6 XeSS: no se encontró libxess.dll junto al juego");
    return false;
  }
  g_xess.create = reinterpret_cast<decltype(g_xess.create)>(GetProcAddress(dll, "xessD3D12CreateContext"));
  g_xess.init = reinterpret_cast<decltype(g_xess.init)>(GetProcAddress(dll, "xessD3D12Init"));
  g_xess.execute = reinterpret_cast<decltype(g_xess.execute)>(GetProcAddress(dll, "xessD3D12Execute"));
  g_xess.velocity = reinterpret_cast<decltype(g_xess.velocity)>(GetProcAddress(dll, "xessSetVelocityScale"));
  if (!g_xess.create || !g_xess.init || !g_xess.execute || !g_xess.velocity) return false;
  const xess_result_t r = g_xess.create(device, &g_xess.context);
  if (r < XESS_RESULT_SUCCESS) {
    REXLOG_ERROR("AC6 XeSS: esta tarjeta o controlador no lo admite ({})", int(r));
    return false;
  }
  g_xess.ready = true;
  return true;
}

void RunXess(ID3D12GraphicsCommandList* list, void*) {
  const xess_result_t r = g_xess.execute(g_xess.context, list, &g_xess.eval);
  if (r < XESS_RESULT_SUCCESS) {
    g_xess.ready = false;
    REXLOG_ERROR("AC6 XeSS: fallo al reescalar ({}); se usa FSR 3.1", int(r));
  }
}

bool EnsureXess(D3D12CommandProcessor& cp, uint32_t rw, uint32_t rh, uint32_t ow, uint32_t oh) {
  if (!g_xess.ready) return false;
  if (g_xess.rw == rw && g_xess.rh == rh && g_xess.ow == ow && g_xess.oh == oh) return true;
  if (g_xess.rw) cp.Ac6AwaitGpuIdle();
  xess_d3d12_init_params_t p{};
  p.outputResolution = {ow, oh};
  const double ratio = double(oh) / rh;
  p.qualitySetting = ratio < 1.05   ? XESS_QUALITY_SETTING_AA
                     : ratio < 1.4  ? XESS_QUALITY_SETTING_ULTRA_QUALITY
                     : ratio < 1.6  ? XESS_QUALITY_SETTING_QUALITY
                     : ratio < 1.85 ? XESS_QUALITY_SETTING_BALANCED
                     : ratio < 2.5  ? XESS_QUALITY_SETTING_PERFORMANCE
                                    : XESS_QUALITY_SETTING_ULTRA_PERFORMANCE;
  p.initFlags = XESS_INIT_FLAG_INVERTED_DEPTH | XESS_INIT_FLAG_LDR_INPUT_COLOR | XESS_INIT_FLAG_RESPONSIVE_PIXEL_MASK;
  const xess_result_t r = g_xess.init(g_xess.context, &p);
  if (r < XESS_RESULT_SUCCESS) {
    g_xess.ready = false;
    REXLOG_ERROR("AC6 XeSS: no se pudo crear {}x{} -> {}x{} ({}); se usa FSR 3.1", rw, rh, ow, oh, int(r));
    return false;
  }
  g_xess.velocity(g_xess.context, float(rw), float(rh));
  REXLOG_ERROR("AC6 reescalado activo: XeSS {}x{} -> {}x{}", rw, rh, ow, oh);
  g_xess.rw = rw;
  g_xess.rh = rh;
  g_xess.ow = ow;
  g_xess.oh = oh;
  g.reset_next = true;
  g.ctx_rw = rw;
  g.ctx_ow = ow;
  return true;
}
#endif

// Prepara el reescalador temporal para estos tamaños y devuelve el que se usará.
Temporal EnsureTemporal(D3D12CommandProcessor& cp, uint32_t rw, uint32_t rh, uint32_t ow, uint32_t oh) {
  using Mode = rex::graphics::ac6fsr::Mode;
  const Mode wanted = rex::graphics::ac6fsr::Selected();
  if (g_temporal == Temporal::kUnset) {
    g_temporal = Temporal::kFsr3;
    [[maybe_unused]] ID3D12Device* device = cp.GetD3D12Provider().GetDevice();
#if defined(REX_AC6_DLSS)
    if (wanted == Mode::kDlss && InitDlss(device)) g_temporal = Temporal::kDlss;
#endif
#if defined(REX_AC6_XESS)
    if (wanted == Mode::kXess && InitXess(device)) g_temporal = Temporal::kXess;
#endif
    if (wanted != Mode::kFsr3 && g_temporal == Temporal::kFsr3)
      REXLOG_ERROR("AC6 reescalado: el elegido no está disponible; se usa FSR 3.1");
  }
#if defined(REX_AC6_DLSS)
  if (g_temporal == Temporal::kDlss && EnsureDlss(cp, rw, rh, ow, oh)) return g_temporal;
#endif
#if defined(REX_AC6_XESS)
  if (g_temporal == Temporal::kXess && EnsureXess(cp, rw, rh, ow, oh)) return g_temporal;
#endif
  if (g_temporal != Temporal::kFsr3) {  // dejó de funcionar
    g_temporal = Temporal::kFsr3;
    g.reset_next = true;
  }
#if defined(REX_AC6_FSR3)
  if (EnsureContext(cp, rw, rh, ow, oh)) return Temporal::kFsr3;
#endif
  return Temporal::kUnset;
}

// NVIDIA Image Scaling: espacial, sin historial ni jitter.
bool DispatchNis(D3D12CommandProcessor& cp, ID3D12Resource* output, uint32_t ow, uint32_t oh, uint32_t rw,
                 uint32_t rh) {
  NISConfig config{};
  if (!NVScalerUpdateConfig(config, float(std::clamp(double(REXCVAR_GET(ac6_nis_sharpness)), 0.0, 1.0)), 0, 0, rw,
                            rh, rw, rh, 0, 0, ow, oh, ow, oh))
    return false;
  ui::d3d12::util::DescriptorCpuGpuHandlePair d[2];
  if (!cp.RequestOneUseSingleViewDescriptors(2, d)) return false;
  ID3D12Device* device = cp.GetD3D12Provider().GetDevice();
  D3D12_SHADER_RESOURCE_VIEW_DESC srv = {};
  srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
  srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
  srv.Texture2D.MipLevels = 1;
  srv.Format = g.color_format;
  device->CreateShaderResourceView(g.color.Get(), &srv, d[0].first);
  D3D12_UNORDERED_ACCESS_VIEW_DESC uav = {};
  uav.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
  uav.Format = output->GetDesc().Format;
  device->CreateUnorderedAccessView(output, nullptr, &uav, d[1].first);
  Transition(cp, g.color.Get(), g.color_state, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
  uint32_t c[kConstantDwords] = {};
  static_assert(kConstantDwords * 4 <= sizeof(NISConfig));
  std::memcpy(c, &config, sizeof(c));
  DeferredCommandList& cl = cp.GetDeferredCommandList();
  cp.SetExternalPipeline(g.pso_nis.Get());
  cl.D3DSetComputeRootSignature(g.root.Get());
  SetConstants(cp, c);
  cl.D3DSetComputeRootDescriptorTable(kSrv0, d[0].second);
  cl.D3DSetComputeRootDescriptorTable(kUav0, d[1].second);
  cp.SubmitBarriers();
  cl.D3DDispatch((ow + 31) / 32, (oh + 23) / 24, 1);
  cp.Ac6InvalidateStateAfterExternalCommands();
  static uint64_t logged = 0;
  const uint64_t size = (uint64_t(rw) << 48) | (uint64_t(rh) << 32) | (ow << 16) | oh;
  if (logged != size) {
    logged = size;
    REXLOG_ERROR("AC6 reescalado activo: NIS {}x{} -> {}x{}", rw, rh, ow, oh);
  }
  return true;
}

// Elige la reproyección de cámara entre los draws que se repiten (medoide).
bool ComputeReprojection(Mat4& r_out, uint32_t& candidates, uint32_t& inliers,
                         double& fov_y) {
  struct Cand {
    Mat4 r;
    double disp[8];
    double fov = 0.0;
  };
  std::vector<Cand> cands;
  const double min_w = REXCVAR_GET(ac6_fsr3_static_distance);
  fov_y = 0.0;
  for (const auto& [key, cur] : g_state.draws_cur) {
    if (std::abs(cur.m[3][3]) < min_w) continue;  // |w| del origen: lejos = mundo, cerca = avión propio
    auto it = g_state.draws_prev.find(key);
    if (it == g_state.draws_prev.end()) continue;
    Mat4 inv;
    if (!Invert(cur, inv)) continue;
    Cand c;
    c.r = Mul(inv, it->second);
    static const double pts[4][2] = {{-0.5, -0.5}, {0.5, -0.5}, {-0.5, 0.5}, {0.5, 0.5}};
    bool ok = true;
    for (int i = 0; i < 4 && ok; ++i) {
      ok = Reproject(c.r, pts[i][0], pts[i][1], 0.002, c.disp[i * 2], c.disp[i * 2 + 1]);
      c.disp[i * 2] -= pts[i][0];
      c.disp[i * 2 + 1] -= pts[i][1];
    }
    if (!ok) continue;
    {
      double sy = std::sqrt(cur.m[0][1] * cur.m[0][1] + cur.m[1][1] * cur.m[1][1] +
                            cur.m[2][1] * cur.m[2][1]);
      if (sy > 1e-6) c.fov = 2.0 * std::atan(1.0 / sy);
    }
    cands.push_back(c);
    if (cands.size() >= 96) break;
  }
  candidates = uint32_t(cands.size());
  inliers = 0;
  // Diagnóstico: muestra de los draws registrados (distancia del origen y si coinciden).
  static auto last_dump = std::chrono::steady_clock::time_point();
  if (REXCVAR_GET(ac6_fsr3_log) &&
      std::chrono::steady_clock::now() - last_dump >= std::chrono::seconds(10)) {
    last_dump = std::chrono::steady_clock::now();
    uint32_t n = 0, matched = 0;
    std::string s;
    for (const auto& [key, cur] : g_state.draws_cur) {
      bool m = g_state.draws_prev.count(key) != 0;
      matched += m;
      if (n++ < 40) {
        char b[64];
        std::snprintf(b, sizeof(b), " %.1f%s", cur.m[3][3], m ? "" : "*");
        s += b;
      }
    }
    REXLOG_WARN("AC6 FSR 3.1 draws: {} registrados, {} repetidos; w:{}", g_state.draws_cur.size(),
                matched, s);
  }
  if (cands.empty()) return false;
  auto dist = [](const Cand& a, const Cand& b) {
    double s = 0.0;
    for (int i = 0; i < 8; ++i) s += std::abs(a.disp[i] - b.disp[i]);
    return s;
  };
  size_t best = 0;
  double best_sum = 1e300;
  for (size_t i = 0; i < cands.size(); ++i) {
    double s = 0.0;
    for (size_t j = 0; j < cands.size(); ++j) s += std::min(dist(cands[i], cands[j]), 1.0);
    if (s < best_sum) {
      best_sum = s;
      best = i;
    }
  }
  for (const Cand& c : cands) {
    if (dist(c, cands[best]) < 0.01) ++inliers;
  }
  if (inliers < 2 && cands.size() > 2) return false;
  fov_y = cands[best].fov;
  r_out = cands[best].r;
  return true;
}

}  // namespace

namespace {

bool Finite(const std::array<float, 16>& m) {
  for (const float v : m)
    if (!std::isfinite(v)) return false;
  return true;
}

Mat4 ToMat(const std::array<float, 16>& a) {
  Mat4 m;
  for (int i = 0; i < 16; ++i) m.m[i / 4][i % 4] = a[i];
  return m;
}

// Puntos del objeto (origen y un punto a 5 unidades por eje) en NDC; falso si alguno queda detrás.
bool ObjectPoints(const std::array<float, 16>& m, double (&out)[4][3]) {
  for (int i = 0; i < 4; ++i) {
    double v[4];
    for (int c = 0; c < 4; ++c) v[c] = double(m[12 + c]) + (i ? 5.0 * m[(i - 1) * 4 + c] : 0.0);
    if (v[3] < 0.1) return false;
    for (int c = 0; c < 3; ++c) out[i][c] = v[c] / v[3];
  }
  return true;
}

// Draws del cuadro anterior ordenados por clave, con sus puntos ya proyectados.
struct PrevPoints {
  uint64_t key = 0;
  uint32_t index = 0;
  bool ok = false;
  double p[4][3];
};
std::vector<PrevPoints> g_prev_points;

// Matriz del cuadro anterior del mismo objeto. Entre varios con la misma malla, el más cercano a donde
// estaría si no se moviera. disp: mayor desplazamiento propio (NDC).
const std::array<float, 16>* PreviousMatrix(uint64_t key, const std::array<float, 16>& cur, const Mat4& r,
                                            double& disp) {
  const auto first = std::lower_bound(g_prev_points.begin(), g_prev_points.end(), key,
                                      [](const PrevPoints& a, uint64_t k) { return a.key < k; });
  if (first == g_prev_points.end() || first->key != key) return nullptr;
  double p[4][3], predicted[4][2];
  if (!ObjectPoints(cur, p)) return nullptr;
  for (int i = 0; i < 4; ++i)
    if (!Reproject(r, p[i][0], p[i][1], p[i][2], predicted[i][0], predicted[i][1])) return nullptr;
  const std::array<float, 16>* best = nullptr;
  disp = 1e9;
  for (auto it = first; it != g_prev_points.end() && it->key == key; ++it) {
    if (it - first >= 64) return nullptr;  // decorado repetido
    if (!it->ok) continue;
    double d = 0.0;
    for (int k = 0; k < 4 && d < disp; ++k)
      d = std::max(d, std::max(std::abs(it->p[k][0] - predicted[k][0]), std::abs(it->p[k][1] - predicted[k][1])));
    if (d < disp) {
      disp = d;
      best = &g_all_prev[it->index].second;
      if (d <= 0.0006) break;  // quieto
    }
  }
  return best;
}

// Publica los draws que se mueven por su cuenta y escribe las matrices de los que traen número.
// max_disp: desplazamiento propio máximo (NDC) para aceptar la pareja del cuadro anterior. En vuelo 0,5
// evita emparejar mal copias de la misma malla; en cinemática la cámara sigue a aviones que respecto al
// fondo se desplazan mucho más, y si se descartan reciben el vector del fondo (fantasmas).
uint32_t UpdateObjects(const Mat4& r, bool have_r, double max_disp, float* out) {
  if (!have_r || !REXCVAR_GET(ac6_fsr_objects)) {
    std::lock_guard lock(g_dynamic_mutex);
    g_dynamic.reset();
    return 0;
  }
  g_prev_points.resize(g_all_prev.size());
  for (uint32_t i = 0; i < g_all_prev.size(); ++i) {
    g_prev_points[i].key = g_all_prev[i].first;
    g_prev_points[i].index = i;
    g_prev_points[i].ok = ObjectPoints(g_all_prev[i].second, g_prev_points[i].p);
  }
  std::sort(g_prev_points.begin(), g_prev_points.end(), [](const PrevPoints& a, const PrevPoints& b) {
    return a.key != b.key ? a.key < b.key : a.index < b.index;
  });
  for (const auto& [key, m] : g_all_cur) {
    double disp = 0.0;
    if (PreviousMatrix(key, m, r, disp) && disp > 0.0006 && disp < max_disp) g_dynamic_age[key] = 30;
  }
  auto keys = std::make_shared<std::unordered_set<uint64_t>>();
  for (auto it = g_dynamic_age.begin(); it != g_dynamic_age.end();) {
    if (!it->second--) {
      it = g_dynamic_age.erase(it);
    } else {
      keys->insert(it->first);
      ++it;
    }
  }
  {
    std::lock_guard lock(g_dynamic_mutex);
    g_dynamic = std::move(keys);
  }
  const uint32_t count = std::min<uint32_t>(uint32_t(g_objects.size()), kMaxObjects);
  for (uint32_t i = 0; i < count; ++i) {
    Mat4 o = r, inv;
    double disp = 0.0;
    if (const auto* before = PreviousMatrix(g_objects[i].first, g_objects[i].second, r, disp);
        before && disp < max_disp && Invert(ToMat(g_objects[i].second), inv))
      o = Mul(inv, ToMat(*before));
    for (int k = 0; k < 16; ++k) out[i * 16 + k] = float(o.m[k / 4][k % 4]);
  }
  return count;
}

// Cámara y reinicio del cuadro (común a D3D12 y Vulkan).
struct CameraPlan {
  Mat4 r;
  bool have_r = false, cinematic = false, reset = false;
  double fov = 0.0;
  uint32_t candidates = 0, inliers = 0;
};

// Ruta del último cuadro reescalado (0 D3D12, 1 Vulkan): cada una lleva su propio historial, así que al cambiar
// (p. ej. al pausar, sin escena aparte) se reinicia.
int g_last_path = -1;

CameraPlan PlanCamera(int path) {
  CameraPlan p;
  const bool switched = g_last_path != path;
  g_last_path = path;
  p.r = Identity();
  p.have_r = ComputeReprojection(p.r, p.candidates, p.inliers, p.fov);
  p.reset = g.reset_next || switched;
  // Cinemáticas: la cámara suele ir cerca de los aviones, sin draws lejanos que sirvan de referencia.
  p.cinematic = REXCVAR_GET(ac6_fsr_cinematics) && ::ac6::CinematicPlaying();
  static bool prev_cinematic = false;
  if (p.cinematic != prev_cinematic) p.reset = true;  // entra o sale de la cinemática
  prev_cinematic = p.cinematic;
  // Corte de escena: había referencias de cámara y ya no se repite ninguna.
  static uint32_t prev_candidates = 0;
  if (!p.candidates && prev_candidates >= 4) p.reset = true;
  // En cinemática, referencias que no se ponen de acuerdo = cambio de plano.
  if (p.cinematic && !p.have_r && p.candidates > 2) p.reset = true;
  prev_candidates = p.candidates;
  if (p.have_r) {
    double x, y;
    if (!Reproject(p.r, 0.0, 0.0, 0.002, x, y) || std::abs(x) > 0.75 || std::abs(y) > 0.75) {
      p.reset = true;  // corte de cámara
    }
  } else {
    p.r = Identity();
  }
  return p;
}

// Constantes de ac6_fsr_motion (las mismas en D3D12 y en Vulkan).
void MotionConstants(uint32_t* c, const CameraPlan& p, float jx, float jy, uint32_t rw, uint32_t rh,
                     bool have_depth, bool hud_mask, uint32_t objects) {
  float* cf = reinterpret_cast<float*>(c);
  for (int i = 0; i < 4; ++i) {
    for (int k = 0; k < 4; ++k) cf[i * 4 + k] = float(p.r.m[i][k]);
  }
  cf[16] = 2.0f * jx / float(rw);
  cf[17] = -2.0f * jy / float(rh);
  cf[18] = 1.0f / float(rw);
  cf[19] = 1.0f / float(rh);
  c[20] = rw;
  c[21] = rh;
  // Profundidad invertida e infinita: d ≈ 1 / distancia.
  cf[22] = float(1.0 / std::max(1.0, double(REXCVAR_GET(ac6_fsr3_near_static))));
  // En cinemática no hay avión propio pegado a la cámara: todo se reproyecta.
  if (p.cinematic) cf[22] = 1.0e30f;
  if (!have_depth) cf[22] = -1.0f;  // sin profundidad: todos los vectores a cero
  c[23] = hud_mask ? 1u : 0u;
  c[24] = objects;
}

float FrameDeltaMs() {
  float dt_ms = 16.67f;
  if (g_state.last_frame.time_since_epoch().count()) {
    dt_ms = std::clamp(
        std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - g_state.last_frame).count(),
        1.0f, 100.0f);
  }
  return dt_ms;
}

}  // namespace

void SetExternalFrame(ID3D12Resource* depth, ID3D12Resource* prehud, ID3D12Resource* hud, ID3D12Resource* ids,
                      float jitter_x, float jitter_y, const ExternalDraws& draws, const ExternalDraws& objects) {
  g_ext = {true, depth, prehud, hud, ids, jitter_x, jitter_y};
  g_all_cur.clear();
  for (const auto& d : draws)
    if (Finite(d.second)) g_all_cur.push_back(d);
  g_objects = objects;
  g_state.draws_cur.clear();
  for (const auto& [key, m] : draws) rex::graphics::ac6fsr::RecordDraw(key, m.data());
  if (depth) ++g_state.log_depth;
}

bool Dispatch(D3D12CommandProcessor& cp, ID3D12Resource* swap_texture,
              const D3D12_SHADER_RESOURCE_VIEW_DESC& swap_srv_desc, uint32_t frontbuffer_ptr,
              ID3D12Resource* output, uint32_t output_width, uint32_t output_height,
              uint32_t render_width, uint32_t render_height, ID3D12Resource* scene) {
  if (!InitGpu(cp) || (!scene && !g.color)) return false;
  ID3D12Resource* const color = scene ? scene : g.color.Get();
  if (rex::graphics::ac6fsr::Selected() == rex::graphics::ac6fsr::Mode::kNis)
    return DispatchNis(cp, output, output_width, output_height, render_width, render_height);
#if defined(REX_AC6_FSR3)
  if (!EnsureRenderTextures(cp, render_width, render_height)) return false;
  const Temporal temporal = EnsureTemporal(cp, render_width, render_height, output_width, output_height);
  if (temporal == Temporal::kUnset) return false;

  // Reproyección de cámara.
  const CameraPlan plan = PlanCamera(0);
  const Mat4& r = plan.r;
  const bool have_r = plan.have_r, cinematic = plan.cinematic;
  const uint32_t candidates = plan.candidates, inliers = plan.inliers;
  const double fov_y = plan.fov;
  bool reset = plan.reset;
  auto fits = [&](ID3D12Resource* t) {
    if (!t) return false;
    const D3D12_RESOURCE_DESC td = t->GetDesc();
    return td.Width == render_width && td.Height == render_height;
  };
  ID3D12Resource* depth = g_ext.valid && fits(g_ext.depth) ? g_ext.depth : g.depth.Get();
  const bool have_depth = g_ext.valid ? fits(g_ext.depth) : g.depth_frame == g.frame;
  if (!have_depth) reset = true;

  // Color antes del HUD: el último resolve 1x a pantalla completa que no es el front buffer.
  int prehud = -1;
  for (int k = 0; k < 2; ++k) {
    int s = (int(g.prehud_next) + 1 + k) & 1;  // el más reciente primero
    if (g.prehud_frame[s] == g.frame && g.prehud_dest[s] != frontbuffer_ptr) {
      prehud = s;
      break;
    }
  }
  ID3D12Resource* prehud_texture = g.prehud[prehud >= 0 ? prehud : 0].Get();
  if (g_ext.valid) {
    prehud = fits(g_ext.prehud) ? 0 : -1;
    if (prehud >= 0) prehud_texture = g_ext.prehud;
  }
  const uint64_t matrices_offset = (g.frame % kMatrixFrames) * uint64_t(kMaxObjects + 1) * 64;
  const D3D12_GPU_VIRTUAL_ADDRESS matrices = g.matrices->GetGPUVirtualAddress() + matrices_offset;
  // Sin referencia de cámara en cinemática se toma la cámara quieta: todo lo que se mueve en pantalla
  // pasa a ser objeto con su propia matriz (inv(M_actual)·M_anterior es exacto por draw).
  const uint32_t objects_count = UpdateObjects(r, have_r || cinematic, cinematic ? 2.0 : 0.5,
                                               reinterpret_cast<float*>(g.matrices_map + matrices_offset));
  static uint32_t log_cinematic = 0;
  if (cinematic) ++log_cinematic;
  ID3D12Resource* ids = objects_count && g_ext.valid && have_depth && fits(g_ext.ids) ? g_ext.ids : nullptr;

  // Vectores de movimiento y máscara.
  ui::d3d12::util::DescriptorCpuGpuHandlePair d[6];
  if (!cp.RequestOneUseSingleViewDescriptors(6, d)) return false;
  ID3D12Device* device = cp.GetD3D12Provider().GetDevice();
  D3D12_SHADER_RESOURCE_VIEW_DESC srv = {};
  srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
  srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
  srv.Texture2D.MipLevels = 1;
  srv.Format = DXGI_FORMAT_R32_FLOAT;
  device->CreateShaderResourceView(depth, &srv, d[0].first);
  device->CreateShaderResourceView(swap_texture, &swap_srv_desc, d[1].first);
  srv.Format = ids ? DXGI_FORMAT_R32G32_FLOAT : DXGI_FORMAT_R32_FLOAT;
  device->CreateShaderResourceView(ids ? ids : depth, &srv, d[5].first);
  srv.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
  if (prehud >= 0) srv.Format = prehud_texture->GetDesc().Format;
  device->CreateShaderResourceView(prehud_texture, &srv, d[2].first);
  D3D12_UNORDERED_ACCESS_VIEW_DESC uav = {};
  uav.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
  uav.Format = DXGI_FORMAT_R16G16_FLOAT;
  device->CreateUnorderedAccessView(g.mv.Get(), nullptr, &uav, d[3].first);
  uav.Format = DXGI_FORMAT_R8_UNORM;
  device->CreateUnorderedAccessView(g.mask.Get(), nullptr, &uav, d[4].first);
  Transition(cp, g.mv.Get(), g.mv_state, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
  Transition(cp, g.mask.Get(), g.mask_state, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);

  float jx = 0.0f, jy = 0.0f;
  if (g_ext.valid) {
    jx = g_ext.jitter_x;
    jy = g_ext.jitter_y;
  } else {
    rex::graphics::ac6fsr::GetJitter(jx, jy);
  }
  uint32_t c[kConstantDwords] = {};
  // Con la escena aparte no hay interfaz que enmascarar.
  MotionConstants(c, plan, jx, jy, render_width, render_height, have_depth, prehud >= 0 && !scene,
                  ids ? objects_count : 0u);
  DeferredCommandList& cl = cp.GetDeferredCommandList();
  cp.SetExternalPipeline(g.pso_motion.Get());
  cl.D3DSetComputeRootSignature(g.root.Get());
  SetConstants(cp, c);
  cl.D3DSetComputeRootDescriptorTable(kSrv0, d[0].second);
  cl.D3DSetComputeRootDescriptorTable(kSrv1, d[1].second);
  cl.D3DSetComputeRootDescriptorTable(kSrv2, d[2].second);
  cl.D3DSetComputeRootDescriptorTable(kUav0, d[3].second);
  cl.D3DSetComputeRootDescriptorTable(kUav1, d[4].second);
  cl.D3DSetComputeRootDescriptorTable(kSrv3, d[5].second);
  cl.D3DSetComputeRootShaderResourceView(kMatrices, matrices);
  cp.SubmitBarriers();
  cl.D3DDispatch((render_width + 7) / 8, (render_height + 7) / 8, 1);
  Transition(cp, g.mv.Get(), g.mv_state, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
  Transition(cp, g.mask.Get(), g.mask_state, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
  if (!scene) Transition(cp, g.color.Get(), g.color_state, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
  cp.SubmitBarriers();

  // FSR 3.1.
  auto now = std::chrono::steady_clock::now();
  const float dt_ms = FrameDeltaMs();
#if defined(REX_AC6_DLSS)
  if (temporal == Temporal::kDlss) {
    NVSDK_NGX_D3D12_DLSS_Eval_Params& e = g_dlss.eval;
    e = {};
    e.Feature.pInColor = color;
    e.Feature.pInOutput = output;
    e.pInDepth = depth;
    e.pInMotionVectors = g.mv.Get();
    e.pInBiasCurrentColorMask = g.mask.Get();
    e.InJitterOffsetX = -jx * float(REXCVAR_GET(ac6_upscale_jitter_scale));
    e.InJitterOffsetY = -jy * float(REXCVAR_GET(ac6_upscale_jitter_scale));
    e.InRenderSubrectDimensions = {render_width, render_height};
    e.InReset = reset ? 1 : 0;
    e.InMVScaleX = float(render_width);
    e.InMVScaleY = float(render_height);
    e.InFrameTimeDeltaInMsec = dt_ms;
    cl.Ac6Callback(&RunDlss, nullptr);
  }
#endif
#if defined(REX_AC6_XESS)
  if (temporal == Temporal::kXess) {
    xess_d3d12_execute_params_t& e = g_xess.eval;
    e = {};
    e.pColorTexture = color;
    e.pVelocityTexture = g.mv.Get();
    e.pDepthTexture = depth;
    e.pResponsivePixelMaskTexture = g.mask.Get();
    e.pOutputTexture = output;
    e.jitterOffsetX = -jx * float(REXCVAR_GET(ac6_upscale_jitter_scale));
    e.jitterOffsetY = -jy * float(REXCVAR_GET(ac6_upscale_jitter_scale));
    e.exposureScale = 1.0f;
    e.resetHistory = reset ? 1 : 0;
    e.inputWidth = render_width;
    e.inputHeight = render_height;
    cl.Ac6Callback(&RunXess, nullptr);
  }
#endif
  if (temporal == Temporal::kFsr3) {
  ffxDispatchDescUpscale& u = g_pending.desc;
  u = {};
  u.header.type = FFX_API_DISPATCH_DESC_TYPE_UPSCALE;
  u.color = ffxApiGetResourceDX12(color, FFX_API_RESOURCE_STATE_COMPUTE_READ);
  u.depth = ffxApiGetResourceDX12(depth, FFX_API_RESOURCE_STATE_COMPUTE_READ);
  u.motionVectors = ffxApiGetResourceDX12(g.mv.Get(), FFX_API_RESOURCE_STATE_COMPUTE_READ);
  u.exposure = ffxApiGetResourceDX12(nullptr);
  u.reactive = ffxApiGetResourceDX12(nullptr);
  u.transparencyAndComposition =
      ffxApiGetResourceDX12(g.mask.Get(), FFX_API_RESOURCE_STATE_COMPUTE_READ);
  u.output = ffxApiGetResourceDX12(output, FFX_API_RESOURCE_STATE_UNORDERED_ACCESS,
                                   FFX_API_RESOURCE_USAGE_UAV);
  // Igual que el ejemplo de AMD: la cámara se desplaza +j y FSR recibe -j.
  u.jitterOffset = {-jx, -jy};
  u.motionVectorScale = {float(render_width), float(render_height)};
  u.renderSize = {render_width, render_height};
  u.upscaleSize = {output_width, output_height};
  const double sharp = REXCVAR_GET(ac6_fsr3_sharpness);
  u.enableSharpening = sharp > 0.0;
  u.sharpness = float(std::clamp(sharp, 0.0, 1.0));
  u.frameTimeDelta = dt_ms;
  u.preExposure = 1.0f;
  u.reset = reset;
  u.cameraNear = 1.0f;
  u.cameraFar = 1.0e6f;
  u.cameraFovAngleVertical = fov_y > 0.05 && fov_y < 3.0 ? float(fov_y) : 0.66f;
  u.viewSpaceToMetersFactor = 1.0f;
  u.flags = 0;
  cl.Ac6Callback(&RunFfx, nullptr);
  }
  cp.Ac6InvalidateStateAfterExternalCommands();
  g_pending.depth = have_depth ? depth : nullptr;
  g_pending.rw = render_width;
  g_pending.rh = render_height;
  g_pending.jx = jx;
  g_pending.jy = jy;
  g_pending.dt = dt_ms;
  g_pending.fov = fov_y > 0.05 && fov_y < 3.0 ? float(fov_y) : 0.66f;
  g_pending.reset = reset;
  g.reset_next = false;
  // Solo un cuadro acumulado (sin reinicio) mantiene el jitter: en los menús no hay profundidad y
  // FSR se reinicia en cada cuadro; con la escena desplazada cada vez y sin historial, el
  // desplazamiento se veía como parpadeo.
  g.dispatched = !reset;

  // Registro.
  ++g_state.log_frames;
  g_state.log_candidates += candidates;
  g_state.log_inliers += inliers;
  if (reset) ++g_state.log_resets;
  if (prehud >= 0) ++g_state.log_prehud;
  if (REXCVAR_GET(ac6_fsr3_log) && now - g_state.last_log >= std::chrono::seconds(5)) {
    double x = 0, y = 0;
    Reproject(r, 0.8, 0.8, 0.01, x, y);  // esquina a ~100 unidades
    REXLOG_WARN(
        "AC6 FSR 3.1: {} cuadros, {}x{} -> {}x{}, referencias {:.1f} (coinciden {:.1f}), "
        "reinicios {}, profundidad {} copias, HUD {} cuadros, fov {:.3f}, esquina ({:.4f},{:.4f}), "
        "jitter ({:.3f},{:.3f}), interfaz aparte {}, objetos {}/{}, cinemática {} cuadros",
        g_state.log_frames, render_width, render_height, output_width, output_height,
        double(g_state.log_candidates) / g_state.log_frames,
        double(g_state.log_inliers) / g_state.log_frames, g_state.log_resets, g_state.log_depth,
        g_state.log_prehud, fov_y, x, y, jx, jy, scene != nullptr, ids ? objects_count : 0, g_dynamic_age.size(),
        log_cinematic);
    log_cinematic = 0;
    g_state.last_log = now;
    g_state.log_frames = g_state.log_candidates = g_state.log_inliers = g_state.log_resets =
        g_state.log_depth = g_state.log_prehud = 0;
  }
  return true;
#else
  return false;
#endif
}

uint32_t VulkanMode() {
  using M = rex::graphics::ac6fsr::Mode;
  switch (rex::graphics::ac6fsr::Selected()) {
    case M::kFsr3: return ::ac6::vk::compose::kFsr3;
    case M::kDlss: return ::ac6::vk::compose::kDlss;
    case M::kXess: return ::ac6::vk::compose::kXess;
    case M::kNis: return ::ac6::vk::compose::kNis;
    default: return ::ac6::vk::compose::kNone;
  }
}

bool FrameGenerationWanted() { return REXCVAR_GET(ac6_frame_generation); }

namespace {
bool DisplayFitsGeneration();
}  // namespace

bool PlanVulkan(uint32_t render_width, uint32_t render_height, uint32_t output_width, uint32_t output_height,
                bool have_depth, bool have_ids, bool pwl, ::ac6::vk::compose::TemporalPlan& out) {
  out = {};
  out.mode = VulkanMode();
  out.rw = render_width;
  out.rh = render_height;
  out.ow = output_width;
  out.oh = output_height;
  out.pwl = pwl;
  out.dt = FrameDeltaMs();
  if (out.mode == ::ac6::vk::compose::kNis) {
    out.sharpness = float(std::clamp(double(REXCVAR_GET(ac6_nis_sharpness)), 0.0, 1.0));
    return true;
  }
  if (out.mode == ::ac6::vk::compose::kNone) return false;
  // Sin datos del renderer (g_ext): sin profundidad, sin jitter y con reinicio en cada cuadro, como en los menús.
  if (!g_ext.valid) have_depth = have_ids = false;
  const CameraPlan plan = PlanCamera(1);
  bool reset = plan.reset || !have_depth;
  out.matrices.resize(size_t(kMaxObjects) * 16);
  const uint32_t objects = UpdateObjects(plan.r, plan.have_r || plan.cinematic, plan.cinematic ? 2.0 : 0.5,
                                         out.matrices.data());
  out.matrices.resize(size_t(objects) * 16);
  out.jx = g_ext.valid ? g_ext.jitter_x : 0.0f;
  out.jy = g_ext.valid ? g_ext.jitter_y : 0.0f;
  MotionConstants(out.constants, plan, out.jx, out.jy, render_width, render_height, have_depth, false,
                  have_ids && have_depth ? objects : 0u);
  out.fov = plan.fov > 0.05 && plan.fov < 3.0 ? float(plan.fov) : 0.66f;
  out.sharpness = float(std::clamp(double(REXCVAR_GET(ac6_fsr3_sharpness)), 0.0, 1.0));
  out.reset = reset;
  out.have_depth = have_depth;
  out.frame = g.frame;
  // E3: generación de cuadros (como Generate en D3D12: con profundidad y si el monitor muestra el doble de cuadros).
  out.generate = REXCVAR_GET(ac6_frame_generation) && have_depth && ::ac6::vk::compose::FrameGenerationAvailable() &&
                 DisplayFitsGeneration();
  // Estado del cuadro (lo mismo que Dispatch): fases del jitter y acumulación.
  g.ctx_rw = render_width;
  g.ctx_rh = render_height;
  g.ctx_ow = output_width;
  g.ctx_oh = output_height;
  g.reset_next = false;
  g.dispatched = !reset;
  ++g_state.log_frames;
  if (reset) ++g_state.log_resets;
  g_state.log_candidates += plan.candidates;
  g_state.log_inliers += plan.inliers;
  const auto now = std::chrono::steady_clock::now();
  if (REXCVAR_GET(ac6_fsr3_log) && now - g_state.last_log >= std::chrono::seconds(5)) {
    REXLOG_WARN("AC6 reescalado Vulkan: {} cuadros, modo {}, {}x{} -> {}x{}, referencias {:.1f} (coinciden {:.1f}), "
                "reinicios {}, fov {:.3f}, jitter ({:.3f},{:.3f}), objetos {}",
                g_state.log_frames, out.mode, render_width, render_height, output_width, output_height,
                double(g_state.log_candidates) / g_state.log_frames,
                double(g_state.log_inliers) / g_state.log_frames, g_state.log_resets, plan.fov, out.jx, out.jy,
                objects);
    g_state.last_log = now;
    g_state.log_frames = g_state.log_candidates = g_state.log_inliers = g_state.log_resets = 0;
  }
  return true;
}

namespace {

// La interfaz sobre una escena reescalada.
bool Overlay(D3D12CommandProcessor& cp, ID3D12Resource* scene, ID3D12Resource* out, D3D12_RESOURCE_STATES& state,
             uint32_t width, uint32_t height) {
  ui::d3d12::util::DescriptorCpuGpuHandlePair d[3];
  if (!cp.RequestOneUseSingleViewDescriptors(3, d)) return false;
  ID3D12Device* device = cp.GetD3D12Provider().GetDevice();
  D3D12_SHADER_RESOURCE_VIEW_DESC srv = {};
  srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
  srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
  srv.Texture2D.MipLevels = 1;
  srv.Format = kComposeFormat;
  device->CreateShaderResourceView(scene, &srv, d[0].first);
  srv.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
  device->CreateShaderResourceView(g_ext.hud, &srv, d[1].first);
  D3D12_UNORDERED_ACCESS_VIEW_DESC uav = {};
  uav.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
  uav.Format = kComposeFormat;
  device->CreateUnorderedAccessView(out, nullptr, &uav, d[2].first);
  Transition(cp, out, state, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
  uint32_t c[kConstantDwords] = {};
  c[20] = width;
  c[21] = height;
  DeferredCommandList& cl = cp.GetDeferredCommandList();
  cp.SetExternalPipeline(g.pso_compose.Get());
  cl.D3DSetComputeRootSignature(g.root.Get());
  SetConstants(cp, c);
  cl.D3DSetComputeRootDescriptorTable(kSrv0, d[0].second);
  cl.D3DSetComputeRootDescriptorTable(kSrv1, d[1].second);
  cl.D3DSetComputeRootDescriptorTable(kUav0, d[2].second);
  cp.SubmitBarriers();
  cl.D3DDispatch((width + 7) / 8, (height + 7) / 8, 1);
  Transition(cp, out, state, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
  return true;
}

}  // namespace

ID3D12Resource* Compose(D3D12CommandProcessor& cp, uint32_t frontbuffer_ptr, uint32_t output_width,
                        uint32_t output_height, uint32_t render_width, uint32_t render_height) {
  if (!g_ext.valid || !g_ext.hud || !g_ext.prehud || !InitGpu(cp)) return nullptr;
  const D3D12_RESOURCE_DESC scene = g_ext.prehud->GetDesc();
  if (scene.Width != render_width || scene.Height != render_height) return nullptr;
  for (auto [texture, state] : {std::pair(std::addressof(g.upscaled), &g.upscaled_state),
                                std::pair(std::addressof(g.composed), &g.composed_state)}) {
    if (*texture && (*texture)->GetDesc().Width == output_width && (*texture)->GetDesc().Height == output_height) continue;
    if (!MakeTexture(cp, output_width, output_height, kComposeFormat, *texture, *state)) return nullptr;
  }
  D3D12_SHADER_RESOURCE_VIEW_DESC srv = {};
  srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
  srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
  srv.Texture2D.MipLevels = 1;
  srv.Format = scene.Format;
  Transition(cp, g.upscaled.Get(), g.upscaled_state, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
  cp.SubmitBarriers();
  const bool ok = Dispatch(cp, g_ext.prehud, srv, frontbuffer_ptr, g.upscaled.Get(), output_width, output_height,
                           render_width, render_height, g_ext.prehud);
  Transition(cp, g.upscaled.Get(), g.upscaled_state, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
  if (!ok || !Overlay(cp, g.upscaled.Get(), g.composed.Get(), g.composed_state, output_width, output_height))
    return nullptr;
  return g.composed.Get();
}

#if defined(REX_AC6_FSR3)
namespace {

void RunFrameGeneration(ID3D12GraphicsCommandList* command_list, void*) {
  g_pending.prepare.commandList = command_list;
  g_pending.generate.commandList = command_list;
  ffxReturnCode_t rc = ffxDispatch(&g.fg_context, &g_pending.prepare.header);
  if (rc == FFX_API_RETURN_OK) rc = ffxDispatch(&g.fg_context, &g_pending.generate.header);
  if (rc != FFX_API_RETURN_OK && !g.fg_failed) {
    g.fg_failed = true;
    REXLOG_ERROR("AC6 generación de cuadros: ffxDispatch falló ({})", uint32_t(rc));
  }
}

bool EnsureFrameGeneration(D3D12CommandProcessor& cp, uint32_t rw, uint32_t rh, uint32_t ow, uint32_t oh) {
  if (g.fg_failed) return false;
  if (g.fg_context && g.fg_rw == rw && g.fg_rh == rh && g.fg_ow == ow && g.fg_oh == oh) return true;
  if (g.fg_context) {
    cp.Ac6AwaitGpuIdle();
    ffxDestroyContext(&g.fg_context, nullptr);
    g.fg_context = nullptr;
  }
  ffxCreateContextDescFrameGeneration create = {};
  create.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATION;
  create.flags = FFX_FRAMEGENERATION_ENABLE_DEPTH_INVERTED | FFX_FRAMEGENERATION_ENABLE_DEPTH_INFINITE;
  create.displaySize = {ow, oh};
  create.maxRenderSize = {rw, rh};
  create.backBufferFormat = FFX_API_SURFACE_FORMAT_R10G10B10A2_UNORM;
  ffxCreateBackendDX12Desc backend = {};
  backend.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_DX12;
  backend.device = cp.GetD3D12Provider().GetDevice();
  create.header.pNext = &backend.header;
  ffxReturnCode_t rc = ffxCreateContext(&g.fg_context, &create.header, nullptr);
  if (rc == FFX_API_RETURN_OK) {
    ffxConfigureDescFrameGeneration configure = {};
    configure.header.type = FFX_API_CONFIGURE_DESC_TYPE_FRAMEGENERATION;
    configure.frameGenerationEnabled = true;
    configure.flags = FFX_FRAMEGENERATION_FLAG_NO_SWAPCHAIN_CONTEXT_NOTIFY;
    configure.generationRect = {0, 0, int32_t(ow), int32_t(oh)};
    rc = ffxConfigure(&g.fg_context, &configure.header);
  }
  if (rc != FFX_API_RETURN_OK) {
    g.fg_failed = true;
    REXLOG_ERROR("AC6 generación de cuadros: no disponible ({})", uint32_t(rc));
    return false;
  }
  g.fg_rw = rw;
  g.fg_rh = rh;
  g.fg_ow = ow;
  g.fg_oh = oh;
  REXLOG_ERROR("AC6 generación de cuadros activa: FSR 3, {}x{} -> {}x{}", rw, rh, ow, oh);
  return true;
}

}  // namespace
#endif

namespace {
// Generar cuadros solo sirve si el monitor puede mostrarlos todos: refresco de al menos el doble
// del ritmo del juego. Sin ese margen, los intermedios tapan a los reales y la imagen va a saltos.
bool DisplayFitsGeneration() {
  if (REXCVAR_GET(ac6_frame_generation_only)) return true;
  using Clock = std::chrono::steady_clock;
  static Clock::time_point last{};
  static double interval = 0.0;
  static bool fits = false, logged = false;
  static double refresh = 0.0;
  if (refresh == 0.0) {
    DEVMODEW dm{};
    dm.dmSize = sizeof(dm);
    refresh = EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &dm) && dm.dmDisplayFrequency > 1
                  ? double(dm.dmDisplayFrequency) : 60.0;
  }
  const auto now = Clock::now();
  const double gap = std::chrono::duration<double, std::milli>(now - last).count();
  last = now;
  if (gap > 100.0) return fits;
  interval = interval == 0.0 ? gap : interval + (gap - interval) * 0.03;
  const double ratio = refresh * interval / 1000.0;
  const bool was = fits;
  fits = ratio >= (fits ? 1.7 : 1.9);
  if (fits != was || !logged) {
    logged = true;
    REXLOG_WARN("AC6 generación de cuadros: {} (monitor {:.0f} Hz, juego {:.1f} FPS)",
                fits ? "activa" : "en pausa, el monitor no llega al doble de FPS", refresh, 1000.0 / interval);
  }
  return fits;
}
}  // namespace

ID3D12Resource* Generate(D3D12CommandProcessor& cp, uint32_t output_width, uint32_t output_height) {
#if defined(REX_AC6_FSR3)
  if (!REXCVAR_GET(ac6_frame_generation) || !g_pending.depth || !DisplayFitsGeneration()) return nullptr;
  if (!EnsureFrameGeneration(cp, g_pending.rw, g_pending.rh, output_width, output_height)) return nullptr;
  for (auto [texture, state] : {std::pair(std::addressof(g.generated), &g.generated_state),
                                std::pair(std::addressof(g.presented), &g.presented_state)}) {
    if (*texture && (*texture)->GetDesc().Width == output_width && (*texture)->GetDesc().Height == output_height) continue;
    if (!MakeTexture(cp, output_width, output_height, kComposeFormat, *texture, *state)) return nullptr;
  }
  // Los cuadros sin escena dejan un hueco en la cuenta: FSR empieza de nuevo.
  static uint64_t last_frame = 0;
  const bool continuous = last_frame + 1 == g.frame;
  last_frame = g.frame;
  g.fg_frame += continuous ? 1 : 2;
  auto& p = g_pending.prepare;
  p = {};
  p.header.type = FFX_API_DISPATCH_DESC_TYPE_FRAMEGENERATION_PREPARE;
  p.frameID = g.fg_frame;
  p.renderSize = {g_pending.rw, g_pending.rh};
  p.jitterOffset = {-g_pending.jx, -g_pending.jy};
  p.motionVectorScale = {float(g_pending.rw), float(g_pending.rh)};
  p.frameTimeDelta = g_pending.dt;
  p.cameraNear = 1.0f;
  p.cameraFar = 1.0e6f;
  p.cameraFovAngleVertical = g_pending.fov;
  p.viewSpaceToMetersFactor = 1.0f;
  p.depth = ffxApiGetResourceDX12(g_pending.depth, FFX_API_RESOURCE_STATE_COMPUTE_READ);
  p.motionVectors = ffxApiGetResourceDX12(g.mv.Get(), FFX_API_RESOURCE_STATE_COMPUTE_READ);
  auto& d = g_pending.generate;
  d = {};
  d.header.type = FFX_API_DISPATCH_DESC_TYPE_FRAMEGENERATION;
  d.presentColor = ffxApiGetResourceDX12(g.upscaled.Get(), FFX_API_RESOURCE_STATE_COMPUTE_READ);
  d.outputs[0] = ffxApiGetResourceDX12(g.generated.Get(), FFX_API_RESOURCE_STATE_UNORDERED_ACCESS,
                                       FFX_API_RESOURCE_USAGE_UAV);
  d.numGeneratedFrames = 1;
  d.reset = g_pending.reset || !continuous;
  d.backbufferTransferFunction = FFX_API_BACKBUFFER_TRANSFER_FUNCTION_SRGB;
  d.minMaxLuminance[1] = 200.0f;
  d.generationRect = {0, 0, int32_t(output_width), int32_t(output_height)};
  d.frameID = g.fg_frame;
  Transition(cp, g.generated.Get(), g.generated_state, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
  cp.SubmitBarriers();
  cp.GetDeferredCommandList().Ac6Callback(&RunFrameGeneration, nullptr);
  cp.Ac6InvalidateStateAfterExternalCommands();
  Transition(cp, g.generated.Get(), g.generated_state, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
  if (d.reset || g.fg_failed) return nullptr;
  if (!Overlay(cp, g.generated.Get(), g.presented.Get(), g.presented_state, output_width, output_height))
    return nullptr;
  return g.presented.Get();
#else
  return nullptr;
#endif
}

void EndFrame() {
  g_state.last_frame = std::chrono::steady_clock::now();
  std::swap(g_state.draws_prev, g_state.draws_cur);
  g_state.draws_cur.clear();
  std::swap(g_all_prev, g_all_cur);
  g_all_cur.clear();
  g_objects.clear();
  ++g.frame;
  g_ext = External{};
  g_accumulating.store(g.dispatched, std::memory_order_relaxed);
  if (!rex::graphics::ac6fsr::Active()) {
    g_state.jitter_on = false;
    return;
  }
  // Secuencia Halton(2,3) con 8·(escala)² fases, como recomienda AMD.
  uint32_t phases = 8;
  if (g.ctx_rw && g.ctx_ow) {
    double s = double(g.ctx_ow) / double(g.ctx_rw);
    phases = std::max<uint32_t>(8, uint32_t(std::ceil(8.0 * s * s)));
  }
  g_state.jitter_phases = phases;
  g_phases.store(phases, std::memory_order_relaxed);
  g_state.jitter_index = (g_state.jitter_index + 1) % phases;
  g_state.jitter_x = float(Halton(g_state.jitter_index + 1, 2) - 0.5);
  g_state.jitter_y = float(Halton(g_state.jitter_index + 1, 3) - 0.5);
  // Solo se desplaza la escena si FSR resolvió el cuadro anterior.
  g_state.jitter_on = g.dispatched;
  g.dispatched = false;
}

void Shutdown(ID3D12Device* device) {
#if defined(REX_AC6_DLSS)
  if (g_dlss.handle) NVSDK_NGX_D3D12_ReleaseFeature(g_dlss.handle);
  if (g_dlss.params) {
    NVSDK_NGX_D3D12_DestroyParameters(g_dlss.params);
    NVSDK_NGX_D3D12_Shutdown1(device);
  }
  g_dlss = Dlss{};
#endif
}

}  // namespace d3d12::ac6fsr
}  // namespace rex::graphics
