// AC6 Vulkan, E1: composición de la imagen final en plume (ver native/ui/ac6_vk_compose.h). Pinta en el búfer
// de Ac6VkSwapchain la imagen del juego (ya con gamma, E1.1), los efectos espaciales del presentador (bilineal,
// CAS, FSR 1, con los SPIR-V del SDK), el recuadro y la interfaz grabada (ImGui), y señala una barrera de línea de
// tiempo. Hilo del presentador. Código propio.

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <native/ui/ac6_vk_compose.h>
#include <rex/ui/ac6_frame_tap.h>

#include "ac6_vk_present.h"
#include "ac6_vk_shaders.h"

#include <plume_vulkan.h>

#include <rex/cvar.h>
#include <rex/logging.h>

// SDK 2.4 de AMD (thirdparty/ffx-sdk-2.4): cargador Vulkan con FSR 3.1.6 y su generación de cuadros.
#include <api/include/ffx_api.h>
#include <api/include/vk/ffx_api_vk.h>
#include <framegeneration/include/ffx_framegeneration.h>
#include <upscalers/include/ffx_upscale.h>
#include <rex/graphics/nis_config.h>

#include "ac6_vk_dlss_xess.h"
#include "shaders/ac6_movie_interpolation.h"
#include "shaders/ac6_movie_remaster.h"
#include "../ac6_movie_hd.h"
#include "shaders/ac6_nis_vk_cs.h"

#include <algorithm>
#include <deque>
#include <future>
#include <string>
#include <atomic>
#include <chrono>
#include <thread>
#include <bit>
#include <cstring>
#include <mutex>
#include <unordered_map>
#include <vector>

REXCVAR_DEFINE_BOOL(ac6_vk_compose, true, "AC6/Vulkan",
                    "E1: compone la imagen final (bilineal, CAS, FSR 1, barras e interfaz) en el renderer Vulkan. "
                    "Sin efecto con FSR 3.1, DLSS, XeSS o NIS");

REXCVAR_DEFINE_BOOL(ac6_vk_upscale, true, "AC6/Vulkan",
                    "E2-E4: FSR 3.1 (y su generación de cuadros), DLSS, XeSS y NIS en la composición Vulkan. "
                    "false: sin reescalar");
REXCVAR_DEFINE_BOOL(ac6_hdr, false, "AC6/Vulkan",
                    "Salida HDR10 (PQ, BT.2020) si la pantalla la admite (Windows con HDR activado). Requiere reiniciar");
REXCVAR_DEFINE_DOUBLE(ac6_hdr_paper_white, 200.0, "AC6/Vulkan",
                      "HDR: brillo del blanco de la imagen del juego, en nits (80-500)");
REXCVAR_DEFINE_DOUBLE(ac6_hdr_peak, 1000.0, "AC6/Vulkan",
                      "HDR: brillo máximo de la pantalla, en nits; las luces más fuertes se expanden hasta él (igual al "
                      "blanco = sin expansión)");
REXCVAR_DEFINE_BOOL(ac6_vk_compose_test, false, "AC6/Testing",
                    "E1 (diagnóstico): el último pase lee la imagen con un shader propio (Load, sin muestreador)");
REXCVAR_DECLARE(bool, ac6_movie_hd);
REXCVAR_DEFINE_BOOL(ac6_movies_60, false, "AC6",
                   "Interpola los videos del disco de 30 a 60 FPS (experimental: donde el movimiento se estima mal, "
                   "la imagen ondula)");
REXCVAR_DEFINE_BOOL(ac6_movies_remaster, true, "AC6",
                    "Remasteriza los videos del disco: quita las bandas de los degradados y los bloques de compresión "
                    "antes de ampliarlos");
REXCVAR_DECLARE(bool, ac6_cutscene_log);

namespace ac6::vk {
plume::RenderDevice* PlumeDevice();
}

namespace ac6::vk::compose {
namespace {

namespace spv {
#include "../../thirdparty/rexglue-sdk/src/ui/shaders/vulkan_spirv/guest_output_bilinear_dither_ps.h"
#include "../../thirdparty/rexglue-sdk/src/ui/shaders/vulkan_spirv/guest_output_bilinear_ps.h"
#include "../../thirdparty/rexglue-sdk/src/ui/shaders/vulkan_spirv/guest_output_ffx_cas_resample_dither_ps.h"
#include "../../thirdparty/rexglue-sdk/src/ui/shaders/vulkan_spirv/guest_output_ffx_cas_resample_ps.h"
#include "../../thirdparty/rexglue-sdk/src/ui/shaders/vulkan_spirv/guest_output_ffx_cas_sharpen_dither_ps.h"
#include "../../thirdparty/rexglue-sdk/src/ui/shaders/vulkan_spirv/guest_output_ffx_cas_sharpen_ps.h"
#include "../../thirdparty/rexglue-sdk/src/ui/shaders/vulkan_spirv/guest_output_ffx_fsr_easu_ps.h"
#include "../../thirdparty/rexglue-sdk/src/ui/shaders/vulkan_spirv/guest_output_ffx_fsr_rcas_dither_ps.h"
#include "../../thirdparty/rexglue-sdk/src/ui/shaders/vulkan_spirv/guest_output_ffx_fsr_rcas_ps.h"
#include "../../thirdparty/rexglue-sdk/src/ui/shaders/vulkan_spirv/guest_output_triangle_strip_rect_vs.h"
}  // namespace spv

constexpr uint32_t kSlots = 3, kUiTextures = 1024;
constexpr plume::RenderFormat kBackFormat = plume::RenderFormat::B8G8R8A8_UNORM;
constexpr plume::RenderFormat kIntermediateFormat = plume::RenderFormat::R10G10B10A2_UNORM;

struct Spirv {
  const uint32_t* code;
  size_t bytes;
};
Spirv EffectSpirv(uint32_t effect) {
  switch (effect) {
    case kBilinear: return {spv::guest_output_bilinear_ps, sizeof(spv::guest_output_bilinear_ps)};
    case kBilinearDither: return {spv::guest_output_bilinear_dither_ps, sizeof(spv::guest_output_bilinear_dither_ps)};
    case kCasSharpen: return {spv::guest_output_ffx_cas_sharpen_ps, sizeof(spv::guest_output_ffx_cas_sharpen_ps)};
    case kCasSharpenDither:
      return {spv::guest_output_ffx_cas_sharpen_dither_ps, sizeof(spv::guest_output_ffx_cas_sharpen_dither_ps)};
    case kCasResample: return {spv::guest_output_ffx_cas_resample_ps, sizeof(spv::guest_output_ffx_cas_resample_ps)};
    case kCasResampleDither:
      return {spv::guest_output_ffx_cas_resample_dither_ps, sizeof(spv::guest_output_ffx_cas_resample_dither_ps)};
    case kFsrEasu: return {spv::guest_output_ffx_fsr_easu_ps, sizeof(spv::guest_output_ffx_fsr_easu_ps)};
    case kFsrRcas: return {spv::guest_output_ffx_fsr_rcas_ps, sizeof(spv::guest_output_ffx_fsr_rcas_ps)};
    case kFsrRcasDither:
      return {spv::guest_output_ffx_fsr_rcas_dither_ps, sizeof(spv::guest_output_ffx_fsr_rcas_dither_ps)};
    default: return {nullptr, 0};
  }
}
// Tamaño de las constantes de cada efecto (BilinearConstants, CasSharpenConstants... de rex::ui::Presenter).
uint32_t EffectConstantsSize(uint32_t effect) {
  switch (effect) {
    case kBilinear:
    case kBilinearDither: return 16;
    case kCasSharpen:
    case kCasSharpenDither: return 12;
    case kCasResample:
    case kCasResampleDither: return 20;
    case kFsrEasu: return 16;
    case kFsrRcas:
    case kFsrRcasDither: return 12;
    default: return 0;
  }
}

// Objetos que la GPU puede estar usando: se sueltan cuando termina el envío `after`.
struct Retired {
  std::unique_ptr<plume::RenderFramebuffer> fb;
  std::unique_ptr<plume::RenderDescriptorSet> set;
  std::unique_ptr<plume::RenderTextureView> view;
  std::unique_ptr<plume::RenderTexture> texture;
  VkImage image = VK_NULL_HANDLE;
  VkDeviceMemory memory = VK_NULL_HANDLE;
  uint32_t ui_descriptor = 0;
  uint64_t after = 0;
};

struct BackBuffer {
  uint64_t key = 0;  // la VkImage
  bool owned = true;  // E5: la imagen de Ac6VkSwapchain no es nuestra
  bool initialized = false;
  uint32_t w = 0, h = 0;
  VkImage image = VK_NULL_HANDLE;
  VkDeviceMemory memory = VK_NULL_HANDLE;
  std::unique_ptr<plume::VulkanTexture> texture;
  std::unique_ptr<plume::RenderFramebuffer> fb;
};

struct Intermediate {
  uint32_t w = 0, h = 0;
  plume::RenderFormat format = plume::RenderFormat::UNKNOWN;
  std::unique_ptr<plume::RenderTexture> texture;
  std::unique_ptr<plume::RenderTextureView> view;
  std::unique_ptr<plume::RenderFramebuffer> fb;
  std::unique_ptr<plume::RenderDescriptorSet> set;
};

struct UiTexture {
  uint32_t w = 0, h = 0;
  std::vector<uint8_t> data;  // hasta que se sube
  std::unique_ptr<plume::RenderTexture> texture;
  std::unique_ptr<plume::RenderTextureView> view;
  uint32_t descriptor = 0;  // 0 = aún no está en la GPU
};

struct Slot {
  std::unique_ptr<plume::RenderCommandList> list;
  std::unique_ptr<plume::RenderCommandFence> fence;
  uint64_t submit = 0;  // 0 = libre
  std::unique_ptr<plume::RenderBuffer> vertices;
  uint64_t vertex_bytes = 0;
  void* vertex_map = nullptr;
  std::unique_ptr<plume::RenderDescriptorSet> vertex_set;
  std::unique_ptr<plume::RenderDescriptorSet> hdr_set;
  std::vector<std::unique_ptr<plume::RenderBuffer>> staging;
  // E5: grabación de video / volcado de cuadros (ac6_tap): copia de la imagen del juego de este cuadro.
  std::unique_ptr<plume::RenderBuffer> tap;
  std::vector<uint8_t> tap_rgbx;
  uint64_t tap_bytes = 0;
  bool tap_pending = false;
  plume::RenderFormat tap_format = plume::RenderFormat::UNKNOWN;
  uint32_t tap_w = 0, tap_h = 0;
  int64_t tap_time = 0;
  uint64_t tap_movie = 0;  // cuadro de un video del disco (ac6_movie_hd lo vuelca)
  // Video del disco remasterizado: subida del cuadro HD de este cuadro.
  std::unique_ptr<plume::RenderBuffer> movie_up;
  void* movie_map = nullptr;
  uint64_t movie_bytes = 0;
};

struct State {
  std::mutex mutex;
  bool tried = false, ok = false, stopped = false;
  std::atomic<bool> swapchain{false};
  std::atomic<bool> init_failed{false};
  plume::RenderDevice* device = nullptr;
  std::unique_ptr<plume::RenderCommandQueue> queue;
  VkSemaphore semaphore = VK_NULL_HANDLE;
  uint64_t value = 0;
  // Efectos.
  std::unique_ptr<plume::RenderSampler> linear_clamp;
  const plume::RenderSampler* linear_clamp_ptr = nullptr;
  plume::RenderDescriptorRange effect_ranges[2];
  std::unique_ptr<plume::RenderShader> rect_vs, effect_ps[kEffectCount];
  std::unique_ptr<plume::RenderPipelineLayout> effect_layout[kEffectCount];
  std::unique_ptr<plume::RenderPipeline> effect_pipeline[kEffectCount][2];  // [0] búfer trasero, [1] intermedio
  std::unique_ptr<plume::RenderShader> test_ps;
  // HDR10: el búfer SDR terminado se convierte a PQ en la imagen HDR del swapchain.
  std::unique_ptr<plume::RenderShader> hdr_ps;
  std::unique_ptr<plume::RenderPipelineLayout> hdr_layout;
  std::unique_ptr<plume::RenderPipeline> hdr_pipeline;
  std::unique_ptr<plume::RenderPipeline> test_pipeline;
  // Interfaz.
  std::unique_ptr<plume::RenderShader> ui_vs, ui_ps;
  std::unique_ptr<plume::RenderPipelineLayout> ui_layout;
  std::unique_ptr<plume::RenderPipeline> ui_pipeline[2];  // [0] triángulos, [1] líneas
  std::unique_ptr<plume::RenderDescriptorSet> ui_textures, ui_samplers;
  std::unique_ptr<plume::RenderSampler> ui_sampler[4];
  std::unique_ptr<plume::RenderTexture> white;
  std::unique_ptr<plume::RenderTextureView> white_view;
  std::vector<uint32_t> free_ui_descriptors;
  // Recursos por cuadro.
  std::vector<BackBuffer> back_buffers;

  Intermediate intermediate[kMaxEffects];
  Intermediate input;  // copia de la imagen del cuadro
  Slot slots[kSlots];
  uint32_t slot = 0;
  uint64_t submits = 0, completed = 0;
  std::vector<Retired> retired;
  std::atomic<uint64_t> composed{0};
  uint64_t failures = 0;
  uint64_t tap_last_token = 0;
};
State g;

// Texturas de la interfaz: se crean desde cualquier hilo (antes incluso que el dispositivo).
std::mutex g_ui_mutex;
std::unordered_map<uint64_t, UiTexture> g_ui;
std::vector<UiTexture> g_ui_dead;
uint64_t g_ui_next = 1;

void Fail(const char* what) {
  if (g.failures++ < 8) REXLOG_ERROR("AC6 VK composición: {}", what);
}

void FreeRetired(bool all) {
  auto* dev = static_cast<plume::VulkanDevice*>(g.device);
  std::erase_if(g.retired, [&](Retired& r) {
    if (!all && r.after > g.completed) return false;
    r.fb.reset();
    r.set.reset();
    r.view.reset();
    r.texture.reset();
    if (r.image) vkDestroyImage(dev->vk, r.image, nullptr);
    if (r.memory) vkFreeMemory(dev->vk, r.memory, nullptr);
    if (r.ui_descriptor) g.free_ui_descriptors.push_back(r.ui_descriptor);
    return true;
  });
}

void Float16ToRgbx(const uint8_t* src, size_t pixels, std::vector<uint8_t>& dst) {
  dst.resize(pixels * 4);
  const auto to_byte = [](uint16_t value) -> uint8_t {
    if (value & 0x8000) return 0;
    if (value >= 0x3C00) return 255;
    const uint32_t exponent = value >> 10;
    if (!exponent) return 0;  // Un subnormal FP16 redondea a cero en 8 bits.
    const uint32_t mantissa = (value & 1023) + 1024;
    const uint32_t shift = 25 - exponent;
    return uint8_t((mantissa * 255 + (1u << (shift - 1))) >> shift);
  };
  for (size_t i = 0; i < pixels; ++i) {
    uint16_t rgb[3];
    std::memcpy(rgb, src + i * 8, sizeof(rgb));
    for (size_t c = 0; c < 3; ++c) dst[i * 4 + c] = to_byte(rgb[c]);
    dst[i * 4 + 3] = 255;
  }
}

void WaitSlot(Slot& s) {
  if (!s.submit) return;
  g.queue->waitForCommandFence(s.fence.get());
  g.completed = std::max(g.completed, s.submit);
  s.submit = 0;
  s.staging.clear();
  if (s.tap_pending) {
    s.tap_pending = false;
    if (const auto* p = static_cast<const uint8_t*>(s.tap->map())) {
      bool rgba8 = s.tap_format == plume::RenderFormat::R8G8B8A8_UNORM;
      if (s.tap_format == plume::RenderFormat::R16G16B16A16_FLOAT) {
        Float16ToRgbx(p, size_t(s.tap_w) * s.tap_h, s.tap_rgbx);
        p = s.tap_rgbx.data();
        rgba8 = true;
      }
      rex::ui::ac6_tap::Push(p, s.tap_w, s.tap_h, s.tap_w * 4, rgba8, s.tap_time, s.tap_movie);
      s.tap->unmap();
    }
  }
}

void WaitAll() {
  for (uint32_t i = 0; i < kSlots; ++i) WaitSlot(g.slots[(g.slot + i) % kSlots]);  // del más viejo (ac6_tap en orden)
  FreeRetired(true);
}

std::unique_ptr<plume::RenderShader> Hlsl(const char* src, bool pixel) {
  std::vector<uint32_t> spirv;
  std::string errors;
  if (!shaders::CompileHlsl(src, pixel, spirv, errors)) {
    REXLOG_ERROR("AC6 VK composición: no compila un shader de la interfaz: {}", errors);
    return nullptr;
  }
  return g.device->createShader(spirv.data(), spirv.size() * 4, "main", plume::RenderShaderFormat::SPIRV);
}

// Interfaz: vértices en un búfer de almacenamiento (sin layout de entrada), texturas sin límite y 4 muestreadores.
const char* kUiVs =
    "struct V { float2 p; float2 uv; uint color; };\n"
    "[[vk::binding(0, 2)]] StructuredBuffer<V> g_V : register(t0, space2);\n"
    "struct P { uint first; uint tex; uint smp; uint textured; float2 inv; }; [[vk::push_constant]] P g_P;\n"
    "struct O { float4 pos : SV_Position; float2 uv : TEXCOORD0; float4 color : COLOR0; };\n"
    "O main(uint id : SV_VertexID) {\n"
    "  V v = g_V[g_P.first + id];\n"
    "  O o;\n"
    "  o.pos = float4(v.p * g_P.inv * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);\n"
    "  o.uv = v.uv;\n"
    "  o.color = float4(v.color & 255u, (v.color >> 8) & 255u, (v.color >> 16) & 255u, v.color >> 24) / 255.0;\n"
    "  return o;\n"
    "}\n";
const char* kUiPs =
    "[[vk::binding(0, 0)]] Texture2D<float4> g_T[] : register(t0, space0);\n"
    "[[vk::binding(0, 1)]] SamplerState g_S[4] : register(s0, space1);\n"
    "struct P { uint first; uint tex; uint smp; uint textured; float2 inv; }; [[vk::push_constant]] P g_P;\n"
    "float4 main(float4 pos : SV_Position, float2 uv : TEXCOORD0, float4 c : COLOR0) : SV_Target {\n"
    "  float4 t = g_P.textured != 0 ? g_T[g_P.tex].SampleLevel(g_S[g_P.smp], uv, 0.0) : float4(1.0, 1.0, 1.0, 1.0);\n"
    "  return t * c;\n"
    "}\n";

bool InitImpl();
bool Init() {
  if (g.tried) return g.ok;
  if (InitImpl()) return true;
  if (g.tried) g.init_failed.store(true, std::memory_order_relaxed);
  return false;
}

bool CreateNativeSemaphore(plume::VulkanDevice* dev) {
  VkSemaphoreTypeCreateInfo type{VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO};
  type.semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE;
  VkSemaphoreCreateInfo info{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, &type};
  return vkCreateSemaphore(dev->vk, &info, nullptr, &g.semaphore) == VK_SUCCESS;
}

bool InitImpl() {
  g.device = PlumeDevice();
  if (!g.device) return false;  // aún no: se reintenta
  g.tried = true;
  auto* dev = static_cast<plume::VulkanDevice*>(g.device);
  g.queue = g.device->createCommandQueue(plume::RenderCommandListType::DIRECT);
  // La barrera es un semáforo de línea de tiempo propio.
  if (!g.queue || !CreateNativeSemaphore(dev)) {
    Fail("no se pudo crear la cola o la barrera");
    return false;
  }
  for (Slot& s : g.slots) {
    s.list = g.queue->createCommandList();
    s.fence = g.device->createCommandFence();
    if (!s.list || !s.fence) return false;
  }
  // Efectos: conjunto 0 = imagen (binding 0) + muestreador inmutable lineal con borde (binding 1).
  plume::RenderSamplerDesc sd;
  sd.minFilter = sd.magFilter = plume::RenderFilter::LINEAR;
  sd.mipmapMode = plume::RenderMipmapMode::NEAREST;
  sd.addressU = sd.addressV = sd.addressW = plume::RenderTextureAddressMode::CLAMP;
  sd.maxLOD = 0.0f;
  g.linear_clamp = g.device->createSampler(sd);
  g.linear_clamp_ptr = g.linear_clamp.get();
  g.effect_ranges[0] = plume::RenderDescriptorRange(plume::RenderDescriptorRangeType::TEXTURE, 0, 1);
  g.effect_ranges[1] = plume::RenderDescriptorRange(plume::RenderDescriptorRangeType::SAMPLER, 1, 1, &g.linear_clamp_ptr);
  const plume::RenderDescriptorSetDesc effect_set(g.effect_ranges, 2);
  // VS propio con la misma cuenta que guest_output_triangle_strip_rect_vs (con el SPIR-V del SDK no se pintaba
  // nada en plume). CompileHlsl invierte la Y: se entrega con el signo cambiado.
  g.rect_vs = Hlsl(
      "struct P { float2 xy; float2 wh; }; [[vk::push_constant]] P g_P;\n"
      "float4 main(uint id : SV_VertexID) : SV_Position {\n"
      "  float2 p = g_P.xy + float2(id & 1u, (id >> 1) & 1u) * g_P.wh;\n"
      "  return float4(p.x, -p.y, 0.0, 1.0);\n"
      "}\n",
      false);
  if (!g.linear_clamp || !g.rect_vs) return false;
  for (uint32_t e = 0; e < kEffectCount; ++e) {
    const Spirv code = EffectSpirv(e);
    g.effect_ps[e] = g.device->createShader(code.code, code.bytes, "main", plume::RenderShaderFormat::SPIRV);
    const uint32_t size = EffectConstantsSize(e);
    const plume::RenderPushConstantRange push[2] = {
        plume::RenderPushConstantRange(0, 0, 0, 16, plume::RenderShaderStageFlag::VERTEX),
        plume::RenderPushConstantRange(1, 0, 16, size, plume::RenderShaderStageFlag::PIXEL)};
    g.effect_layout[e] =
        g.device->createPipelineLayout(plume::RenderPipelineLayoutDesc(push, size ? 2 : 1, &effect_set, 1, false, true));
    if (!g.effect_ps[e] || !g.effect_layout[e]) return false;
    for (uint32_t k = 0; k < 2; ++k) {
      plume::RenderGraphicsPipelineDesc d;
      d.pipelineLayout = g.effect_layout[e].get();
      d.vertexShader = g.rect_vs.get();
      d.pixelShader = g.effect_ps[e].get();
      d.primitiveTopology = plume::RenderPrimitiveTopology::TRIANGLE_STRIP;
      d.cullMode = plume::RenderCullMode::NONE;
      d.renderTargetCount = 1;
      d.renderTargetFormat[0] = k ? kIntermediateFormat : kBackFormat;
      d.renderTargetBlend[0] = plume::RenderBlendDesc::Copy();
      g.effect_pipeline[e][k] = g.device->createGraphicsPipeline(d);
      if (!g.effect_pipeline[e][k]) {
        Fail("no se pudo crear un pipeline de efecto");
        return false;
      }
    }
  }
  // Diagnóstico (ac6_vk_compose_test): mismo layout que el bilineal.
  g.test_ps = Hlsl(
      "[[vk::binding(0, 0)]] Texture2D<float4> g_T : register(t0, space0);\n"
      "struct P { [[vk::offset(16)]] int2 off; float2 inv; }; [[vk::push_constant]] P g_P;\n"
      "float4 main(float4 pos : SV_Position) : SV_Target {\n"
      "  uint w, h; g_T.GetDimensions(w, h);\n"
      "  float2 uv = (pos.xy - float2(g_P.off)) * g_P.inv;\n"
      "  return float4(g_T.Load(int3(int2(uv * float2(w, h)), 0)).rgb, 1.0);\n"
      "}\n",
      true);
  if (g.test_ps) {
    plume::RenderGraphicsPipelineDesc d;
    d.pipelineLayout = g.effect_layout[kBilinear].get();
    d.vertexShader = g.rect_vs.get();
    d.pixelShader = g.test_ps.get();
    d.primitiveTopology = plume::RenderPrimitiveTopology::TRIANGLE_STRIP;
    d.cullMode = plume::RenderCullMode::NONE;
    d.renderTargetCount = 1;
    d.renderTargetFormat[0] = kBackFormat;
    d.renderTargetBlend[0] = plume::RenderBlendDesc::Copy();
    g.test_pipeline = g.device->createGraphicsPipeline(d);
  }
  // HDR10: sRGB (gamma 2.2, como la pantalla para la que se hizo el juego) -> lineal -> luces expandidas hasta
  // el pico -> BT.2020 -> PQ.
  g.hdr_ps = Hlsl(
      "[[vk::binding(0, 0)]] Texture2D<float4> g_T : register(t0, space0);\n"
      "struct P { [[vk::offset(16)]] float paper; float peak; float2 size; }; [[vk::push_constant]] P g_P;\n"
      "float3 Pq(float3 l) {\n"
      "  const float m1 = 0.1593017578125, m2 = 78.84375, c1 = 0.8359375, c2 = 18.8515625, c3 = 18.6875;\n"
      "  float3 y = pow(saturate(l), m1);\n"
      "  return pow((c1 + c2 * y) / (1.0 + c3 * y), m2);\n"
      "}\n"
      "float4 main(float4 pos : SV_Position) : SV_Target {\n"
      "  float3 c = pow(saturate(g_T.Load(int3(int2(pos.xy), 0)).rgb), 2.2);\n"
      "  float l = dot(c, float3(0.2126, 0.7152, 0.0722));\n"
      "  float t = saturate((l - 0.75) / 0.25);\n"
      "  float nits = l * g_P.paper + max(g_P.peak - g_P.paper, 0.0) * t * t * t;\n"
      "  c *= l > 1e-5 ? nits / l : g_P.paper;\n"
      "  float3 r = float3(dot(c, float3(0.6274, 0.3293, 0.0433)), dot(c, float3(0.0691, 0.9195, 0.0114)),\n"
      "                    dot(c, float3(0.0164, 0.0880, 0.8956)));\n"
      "  return float4(Pq(r / 10000.0), 1.0);\n"
      "}\n",
      true);
  if (g.hdr_ps) {
    const plume::RenderPushConstantRange push[2] = {
        plume::RenderPushConstantRange(0, 0, 0, 16, plume::RenderShaderStageFlag::VERTEX),
        plume::RenderPushConstantRange(1, 0, 16, 16, plume::RenderShaderStageFlag::PIXEL)};
    g.hdr_layout = g.device->createPipelineLayout(plume::RenderPipelineLayoutDesc(push, 2, &effect_set, 1, false, true));
    plume::RenderGraphicsPipelineDesc d;
    d.pipelineLayout = g.hdr_layout.get();
    d.vertexShader = g.rect_vs.get();
    d.pixelShader = g.hdr_ps.get();
    d.primitiveTopology = plume::RenderPrimitiveTopology::TRIANGLE_STRIP;
    d.cullMode = plume::RenderCullMode::NONE;
    d.renderTargetCount = 1;
    d.renderTargetFormat[0] = plume::RenderFormat::R10G10B10A2_UNORM;
    d.renderTargetBlend[0] = plume::RenderBlendDesc::Copy();
    if (g.hdr_layout) g.hdr_pipeline = g.device->createGraphicsPipeline(d);
    for (uint32_t i = 0; g.hdr_pipeline && i < kSlots; ++i) g.slots[i].hdr_set = g.device->createDescriptorSet(effect_set);
  }
  if (REXCVAR_GET(ac6_hdr) && !g.hdr_pipeline) Fail("no se pudo crear el pase HDR");
  // Interfaz.
  g.ui_vs = Hlsl(kUiVs, false);
  g.ui_ps = Hlsl(kUiPs, true);
  const plume::RenderDescriptorRange tex(plume::RenderDescriptorRangeType::TEXTURE, 0, kUiTextures);
  const plume::RenderDescriptorRange smp(plume::RenderDescriptorRangeType::SAMPLER, 0, 4);
  const plume::RenderDescriptorRange buf(plume::RenderDescriptorRangeType::STRUCTURED_BUFFER, 0, 1);
  const plume::RenderDescriptorSetDesc ui_sets[3] = {plume::RenderDescriptorSetDesc(&tex, 1, true, kUiTextures),
                                                     plume::RenderDescriptorSetDesc(&smp, 1),
                                                     plume::RenderDescriptorSetDesc(&buf, 1)};
  const plume::RenderPushConstantRange ui_push(0, 0, 0, 24,
                                               plume::RenderShaderStageFlag::VERTEX | plume::RenderShaderStageFlag::PIXEL);
  g.ui_layout = g.device->createPipelineLayout(plume::RenderPipelineLayoutDesc(&ui_push, 1, ui_sets, 3, false, true));
  g.ui_textures = g.device->createDescriptorSet(ui_sets[0]);
  g.ui_samplers = g.device->createDescriptorSet(ui_sets[1]);
  if (!g.ui_vs || !g.ui_ps || !g.ui_layout || !g.ui_textures || !g.ui_samplers) return false;
  for (uint32_t i = 0; i < kSlots; ++i) {
    g.slots[i].vertex_set = g.device->createDescriptorSet(ui_sets[2]);
    if (!g.slots[i].vertex_set) return false;
  }
  for (uint32_t i = 0; i < 4; ++i) {
    plume::RenderSamplerDesc u;
    u.minFilter = u.magFilter = (i & 1) ? plume::RenderFilter::LINEAR : plume::RenderFilter::NEAREST;
    u.mipmapMode = plume::RenderMipmapMode::NEAREST;
    u.addressU = u.addressV = u.addressW =
        (i & 2) ? plume::RenderTextureAddressMode::WRAP : plume::RenderTextureAddressMode::CLAMP;
    u.maxLOD = 0.0f;
    g.ui_sampler[i] = g.device->createSampler(u);
    if (!g.ui_sampler[i]) return false;
    g.ui_samplers->setSampler(i, g.ui_sampler[i].get());
  }
  // Índice 0: textura válida (los draws sin textura no la leen).
  g.white = g.device->createTexture(plume::RenderTextureDesc::Texture2D(1, 1, 1, plume::RenderFormat::R8G8B8A8_UNORM));
  if (!g.white) return false;
  g.white_view = g.white->createTextureView(plume::RenderTextureViewDesc::Texture2D(plume::RenderFormat::R8G8B8A8_UNORM));
  g.ui_textures->setTexture(0, g.white.get(), plume::RenderTextureLayout::SHADER_READ, g.white_view.get());
  for (uint32_t i = kUiTextures - 1; i >= 1; --i) g.free_ui_descriptors.push_back(i);
  for (uint32_t i = 0; i < 2; ++i) {
    plume::RenderGraphicsPipelineDesc d;
    d.pipelineLayout = g.ui_layout.get();
    d.vertexShader = g.ui_vs.get();
    d.pixelShader = g.ui_ps.get();
    d.primitiveTopology = i ? plume::RenderPrimitiveTopology::LINE_LIST : plume::RenderPrimitiveTopology::TRIANGLE_LIST;
    d.cullMode = plume::RenderCullMode::NONE;
    d.renderTargetCount = 1;
    d.renderTargetFormat[0] = kBackFormat;
    plume::RenderBlendDesc b = plume::RenderBlendDesc::AlphaBlend();
    b.dstBlendAlpha = plume::RenderBlend::ONE;
    d.renderTargetBlend[0] = b;
    g.ui_pipeline[i] = g.device->createGraphicsPipeline(d);
    if (!g.ui_pipeline[i]) return false;
  }
  g.ok = true;
  REXLOG_WARN("AC6 VK composición: lista (efectos, recuadro e interfaz en Vulkan)");
  return true;
}

// Búfer de Ac6VkSwapchain en el mismo dispositivo; la imagen es suya.
BackBuffer* WrapBackBuffer(VkImage image, uint32_t w, uint32_t h, bool hdr = false) {
  for (BackBuffer& b : g.back_buffers)
    if (b.key == uint64_t(image) && b.w == w && b.h == h) return &b;
  auto* dev = static_cast<plume::VulkanDevice*>(g.device);
  BackBuffer b;
  b.key = uint64_t(image);
  b.owned = false;
  b.w = w;
  b.h = h;
  b.image = image;
  b.texture = std::make_unique<plume::VulkanTexture>(dev, image);
  const VkFormat vk_format = hdr ? VK_FORMAT_A2B10G10R10_UNORM_PACK32 : VK_FORMAT_B8G8R8A8_UNORM;
  b.texture->desc =
      plume::RenderTextureDesc::ColorTarget(w, h, hdr ? plume::RenderFormat::R10G10B10A2_UNORM : kBackFormat);
  b.texture->imageFormat = vk_format;
  b.texture->fillSubresourceRange();
  b.texture->createImageView(vk_format);
  const plume::RenderTexture* t = b.texture.get();
  b.fb = g.device->createFramebuffer(plume::RenderFramebufferDesc(&t, 1));
  if (!b.fb) return nullptr;
  b.initialized = true;  // Ac6VkSwapchain la deja en GENERAL al crearla
  g.back_buffers.push_back(std::move(b));
  return &g.back_buffers.back();
}

void RetireBackBuffer(BackBuffer& b) {
  Retired r;
  r.fb = std::move(b.fb);
  r.texture = std::move(b.texture);  // no es dueña de la imagen; suelta su vista
  r.image = b.owned ? b.image : VK_NULL_HANDLE;
  r.memory = b.memory;
  r.after = g.submits + 1;  // también la lista que se está grabando
  g.retired.push_back(std::move(r));
}

Intermediate* EnsureTarget(Intermediate& m, uint32_t w, uint32_t h, plume::RenderFormat format, bool storage = false);

Intermediate* EnsureIntermediate(uint32_t i, uint32_t w, uint32_t h) {
  return EnsureTarget(g.intermediate[i], w, h, kIntermediateFormat);
}

// Copia propia de la imagen del cuadro.
Intermediate* EnsureInput(uint32_t w, uint32_t h, bool ten_bits) {
  return EnsureTarget(g.input, w, h, ten_bits ? plume::RenderFormat::R10G10B10A2_UNORM : plume::RenderFormat::R8G8B8A8_UNORM);
}

Intermediate* EnsureTarget(Intermediate& m, uint32_t w, uint32_t h, plume::RenderFormat format, bool storage) {
  if (m.texture && m.w == w && m.h == h && m.format == format) return &m;
  if (m.texture) {
    Retired r;
    r.fb = std::move(m.fb);
    r.set = std::move(m.set);
    r.view = std::move(m.view);
    r.texture = std::move(m.texture);
    r.after = g.submits + 1;  // también la lista que se está grabando
    g.retired.push_back(std::move(r));
  }
  plume::RenderTextureDesc desc = plume::RenderTextureDesc::ColorTarget(w, h, format);
  if (storage) desc.flags |= plume::RenderTextureFlag::STORAGE;
  m.texture = g.device->createTexture(desc);
  if (!m.texture) return nullptr;
  m.view = m.texture->createTextureView(plume::RenderTextureViewDesc::Texture2D(format));
  const plume::RenderTexture* t = m.texture.get();
  m.fb = g.device->createFramebuffer(plume::RenderFramebufferDesc(&t, 1));
  m.set = g.device->createDescriptorSet(plume::RenderDescriptorSetDesc(g.effect_ranges, 2));
  if (!m.view || !m.fb || !m.set) return nullptr;
  m.set->setTexture(0, m.texture.get(), plume::RenderTextureLayout::SHADER_READ, m.view.get());
  m.w = w;
  m.h = h;
  m.format = format;
  return &m;
}

// Sube a la GPU las texturas de la interfaz que se usan en este cuadro; devuelve su descriptor.
uint32_t UiDescriptor(uint64_t id, plume::RenderCommandList& list, Slot& slot) {
  std::lock_guard lock(g_ui_mutex);
  auto it = g_ui.find(id);
  if (it == g_ui.end()) return 0;
  UiTexture& t = it->second;
  if (t.descriptor) return t.descriptor;
  if (g.free_ui_descriptors.empty() || t.data.empty()) return 0;
  t.texture = g.device->createTexture(plume::RenderTextureDesc::Texture2D(t.w, t.h, 1, plume::RenderFormat::R8G8B8A8_UNORM));
  if (!t.texture) return 0;
  t.view = t.texture->createTextureView(plume::RenderTextureViewDesc::Texture2D(plume::RenderFormat::R8G8B8A8_UNORM));
  auto staging = g.device->createBuffer(plume::RenderBufferDesc::UploadBuffer(t.data.size()));
  void* map = staging ? staging->map() : nullptr;
  if (!t.view || !map) {
    t.texture.reset();
    t.view.reset();
    return 0;
  }
  std::memcpy(map, t.data.data(), t.data.size());
  staging->unmap();
  list.barriers(plume::RenderBarrierStage::COPY,
                plume::RenderTextureBarrier(t.texture.get(), plume::RenderTextureLayout::COPY_DEST));
  list.copyTextureRegion(plume::RenderTextureCopyLocation::Subresource(t.texture.get()),
                         plume::RenderTextureCopyLocation::PlacedFootprint(staging.get(), plume::RenderFormat::R8G8B8A8_UNORM,
                                                                           t.w, t.h, 1, t.w));
  list.barriers(plume::RenderBarrierStage::GRAPHICS,
                plume::RenderTextureBarrier(t.texture.get(), plume::RenderTextureLayout::SHADER_READ));
  slot.staging.push_back(std::move(staging));
  t.descriptor = g.free_ui_descriptors.back();
  g.free_ui_descriptors.pop_back();
  g.ui_textures->setTexture(t.descriptor, t.texture.get(), plume::RenderTextureLayout::SHADER_READ, t.view.get());
  t.data.clear();
  t.data.shrink_to_fit();
  return t.descriptor;
}

void CollectDeadUiTextures() {
  std::lock_guard lock(g_ui_mutex);
  for (UiTexture& t : g_ui_dead) {
    Retired r;
    r.view = std::move(t.view);
    r.texture = std::move(t.texture);
    r.ui_descriptor = t.descriptor;
    r.after = g.submits + 1;  // también la lista que se está grabando
    g.retired.push_back(std::move(r));
  }
  g_ui_dead.clear();
}

bool Submit(Slot& s, const present::Source& src) {
  auto* q = static_cast<plume::VulkanCommandQueue*>(g.queue.get());
  auto* list = static_cast<plume::VulkanCommandList*>(s.list.get());
  auto* fence = static_cast<plume::VulkanCommandFence*>(s.fence.get());
  const uint64_t signal = g.value + 1;
  const uint64_t wait = src.value;
  VkSemaphore wait_semaphore = VkSemaphore(src.semaphore);
  const uint32_t waits = wait_semaphore ? 1 : 0;  // sin imagen del juego no se espera a nada
  VkTimelineSemaphoreSubmitInfo timeline{VK_STRUCTURE_TYPE_TIMELINE_SEMAPHORE_SUBMIT_INFO};
  timeline.waitSemaphoreValueCount = waits;
  timeline.pWaitSemaphoreValues = &wait;
  timeline.signalSemaphoreValueCount = 1;
  timeline.pSignalSemaphoreValues = &signal;
  const VkPipelineStageFlags stage = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
  VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
  submit.pNext = &timeline;
  submit.waitSemaphoreCount = waits;
  submit.pWaitSemaphores = &wait_semaphore;
  submit.pWaitDstStageMask = &stage;
  submit.commandBufferCount = 1;
  submit.pCommandBuffers = &list->vk;
  submit.signalSemaphoreCount = 1;
  submit.pSignalSemaphores = &g.semaphore;
  VkResult res;
  {
    std::lock_guard lock(*q->queue->mutex);
    res = vkQueueSubmit(q->queue->vk, 1, &submit, fence->vk);
  }
  if (res != VK_SUCCESS) return false;
  g.value = signal;
  s.submit = ++g.submits;
  return true;
}

// ---------------------------------------------------------------------------------------------
// E2: reescalado en Vulkan (FSR 3.1, NIS; DLSS y XeSS más adelante). El CP calcula el plan del cuadro
// (ac6_fsr.cpp, PlanVulkan) y aquí se aplica: vectores de movimiento y máscara (ac6_fsr_motion), el reescalador
// y la interfaz con la gamma encima (ac6_fsr_compose + apply_gamma). El resultado entra en la cadena de efectos
// de E1 en lugar de la imagen del cuadro.

constexpr uint32_t kMaxObjectMatrices = 1024;  // kMaxObjects de ac6_fsr.cpp, redondeado
constexpr uint32_t kRampWords = 256 + 384;

std::atomic<uint64_t> g_presented_generated{0};
std::mutex g_plan_mutex;
std::deque<std::pair<uint64_t, TemporalPlan>> g_plans;

bool TakePlan(uint64_t token, TemporalPlan& out) {
  std::lock_guard lock(g_plan_mutex);
  for (auto it = g_plans.begin(); it != g_plans.end(); ++it) {
    if (it->first != token) continue;
    out = std::move(it->second);
    g_plans.erase(g_plans.begin(), it + 1);
    return true;
  }
  return false;
}

// AMD FidelityFX con backend Vulkan, cargado al usarlo: el cargador del SDK 2.4 (amd_fidelityfx_loader_vk.dll, con
// FSR 3.1.6 y su generación de cuadros) o, si falta, la DLL 3.1.4 (amd_fidelityfx_vk.dll).
struct FsrVk {
  bool tried = false, ok = false;
  std::atomic<bool> loaded{false};  // LoadFsrVk terminó (ok dice cómo)
  bool loader = false;   // cargador del SDK 2.4
  uint64_t version = 0;  // 3.1.x más reciente que ofrece el cargador (0 = la que elija)
  std::string version_name;
  HMODULE dll = nullptr;
  PfnFfxCreateContext create = nullptr;
  PfnFfxDestroyContext destroy = nullptr;
  PfnFfxConfigure configure = nullptr;
  PfnFfxQuery query = nullptr;
  PfnFfxDispatch dispatch = nullptr;
  ffxContext context = nullptr;
  uint32_t rw = 0, rh = 0, ow = 0, oh = 0;
  bool failed = false;  // no se pudo crear el contexto: se deja de ofrecer
  // Creación en segundo plano (compila sus pipelines: 1-2 s); mientras, el cuadro va con reescalado bilineal.
  std::future<ffxContext> pending, fg_pending;
  uint32_t pending_size[4] = {}, fg_pending_size[4] = {};
  // E3: generación de cuadros (sin swapchain de FidelityFX: genera a una textura y el CP reparte los cuadros).
  ffxContext fg = nullptr;
  uint32_t fg_rw = 0, fg_rh = 0, fg_ow = 0, fg_oh = 0;
  bool fg_failed = false;
};
FsrVk g_fsr;

// GetDeviceProcAddr para FidelityFX: las funciones de instancia (p. ej. de VK_EXT_debug_utils) no salen de
// vkGetDeviceProcAddr; sin esto, la DLL llamaba a un puntero nulo a los pocos segundos.
VkInstance g_ffx_instance = VK_NULL_HANDLE;
PFN_vkVoidFunction VKAPI_CALL FfxGetDeviceProcAddr(VkDevice device, const char* name) {
  PFN_vkVoidFunction f = vkGetDeviceProcAddr(device, name);
  const std::string n(name);
  // Funciones con sufijo de una extensión ya en el núcleo (p. ej. vkGetBufferMemoryRequirements2KHR, de Vulkan
  // 1.1): el dispositivo no activa la extensión y por ese nombre no hay función; la DLL llamaba a un puntero nulo.
  if (!f && n.size() > 3 && n.compare(n.size() - 3, 3, "KHR") == 0)
    f = vkGetDeviceProcAddr(device, n.substr(0, n.size() - 3).c_str());
  // Solo las de instancia se buscan en la instancia: para una de dispositivo, el cargador devolvería un trampolín
  // con el hueco vacío.
  if (!f && g_ffx_instance && n.rfind("vkGetPhysicalDevice", 0) == 0) f = vkGetInstanceProcAddr(g_ffx_instance, name);
  if (!f) {
    static std::mutex m;
    static std::vector<std::string> logged;
    std::lock_guard lock(m);
    if (std::find(logged.begin(), logged.end(), name) == logged.end()) {
      logged.emplace_back(name);
      REXLOG_WARN("AC6 reescalado Vulkan: FidelityFX pide {} y no está disponible", name);
    }
  }
  return f;
}

VkDeviceContext FfxDeviceContext() {
  auto* dev = static_cast<plume::VulkanDevice*>(g.device);
  g_ffx_instance = dev->renderInterface ? dev->renderInterface->instance : VK_NULL_HANDLE;
  return VkDeviceContext{dev->vk, dev->physicalDevice, FfxGetDeviceProcAddr};
}

bool LoadFsrVk() {
  static std::mutex m;
  std::lock_guard lock(m);
  if (g_fsr.tried) return g_fsr.ok;
  g_fsr.tried = true;
  wchar_t path[MAX_PATH] = {};
  GetModuleFileNameW(nullptr, path, MAX_PATH);
  std::wstring dir(path);
  dir.resize(dir.find_last_of(L"\\/") + 1);
  const DWORD flags = LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS;
  g_fsr.dll = LoadLibraryExW((dir + L"amd_fidelityfx_loader_vk.dll").c_str(), nullptr, flags);
  g_fsr.loader = g_fsr.dll != nullptr;
  if (!g_fsr.dll) {
    REXLOG_ERROR("AC6 reescalado Vulkan: falta amd_fidelityfx_loader_vk.dll; se usa la DLL 3.1.4");
    g_fsr.dll = LoadLibraryExW((dir + L"amd_fidelityfx_vk.dll").c_str(), nullptr, flags);
  }
  if (!g_fsr.dll) {
    REXLOG_ERROR("AC6 reescalado Vulkan: falta amd_fidelityfx_vk.dll junto al exe");
    g_fsr.loaded.store(true);
    return false;
  }
  g_fsr.create = reinterpret_cast<PfnFfxCreateContext>(GetProcAddress(g_fsr.dll, "ffxCreateContext"));
  g_fsr.destroy = reinterpret_cast<PfnFfxDestroyContext>(GetProcAddress(g_fsr.dll, "ffxDestroyContext"));
  g_fsr.configure = reinterpret_cast<PfnFfxConfigure>(GetProcAddress(g_fsr.dll, "ffxConfigure"));
  g_fsr.query = reinterpret_cast<PfnFfxQuery>(GetProcAddress(g_fsr.dll, "ffxQuery"));
  g_fsr.dispatch = reinterpret_cast<PfnFfxDispatch>(GetProcAddress(g_fsr.dll, "ffxDispatch"));
  g_fsr.ok = g_fsr.create && g_fsr.destroy && g_fsr.configure && g_fsr.query && g_fsr.dispatch;
  REXLOG_WARN("AC6 FidelityFX: DLL cargada ({}), consultando versiones", g_fsr.ok ? "funciones completas" : "incompleta");
  if (g_fsr.ok && g_fsr.loader) {
    // La 3.1.x más reciente (FSR 4 exige otra tarjeta y otros datos).
    VkDeviceContext device = FfxDeviceContext();
    ffxQueryDescGetVersions q = {};
    q.header.type = FFX_API_QUERY_DESC_TYPE_GET_VERSIONS;
    q.createDescType = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE;
    q.device = &device;
    uint64_t count = 0;
    q.outputCount = &count;
    g_fsr.query(nullptr, &q.header);
    std::vector<uint64_t> ids(count);
    std::vector<const char*> names(count);
    q.versionIds = ids.data();
    q.versionNames = names.data();
    if (count && g_fsr.query(nullptr, &q.header) == FFX_API_RETURN_OK) {
      for (uint64_t i = 0; i < count; ++i) {
        if (!names[i]) continue;
        const std::string name = names[i];
        REXLOG_WARN("AC6 reescalado Vulkan: versión de FSR disponible {}", name);
        if (name.rfind("3.", 0) == 0 && name > g_fsr.version_name) {
          g_fsr.version_name = name;
          g_fsr.version = ids[i];
        }
      }
    }
  }
  g_fsr.loaded.store(true);
  return g_fsr.ok;
}

// Descripción del backend para crear un contexto (cargador 2.4 o DLL 3.1.4).
struct FfxBackend {
  ffxCreateBackendVKDesc desc{};
  ffxCreateBackendVKDesc_DEPRECATED old{};
  ffxOverrideVersion override_version{};
  ffxApiHeader* Fill(bool upscale) {
    const VkDeviceContext device = FfxDeviceContext();
    if (!g_fsr.loader) {
      old.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_VK_DEPRECATED;
      old.vkDevice = device.vkDevice;
      old.vkPhysicalDevice = device.vkPhysicalDevice;
      old.vkDeviceProcAddr = device.vkDeviceProcAddr;
      return &old.header;
    }
    desc.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_VK;
    desc.deviceContext = device;
    if (upscale && g_fsr.version) {
      override_version.header.type = FFX_API_DESC_TYPE_OVERRIDE_VERSION;
      override_version.versionId = g_fsr.version;
      desc.header.pNext = &override_version.header;
    }
    return &desc.header;
  }
};

FfxApiResource FfxRes(plume::RenderTexture* t, uint32_t state, bool storage) {
  auto* vt = static_cast<plume::VulkanTexture*>(t);
  VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
  ci.imageType = VK_IMAGE_TYPE_2D;
  ci.format = vt->imageFormat;
  ci.extent = {uint32_t(vt->desc.width), vt->desc.height, 1};
  ci.mipLevels = 1;
  ci.arrayLayers = 1;
  ci.samples = VK_SAMPLE_COUNT_1_BIT;
  ci.usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
  if (vt->desc.flags & plume::RenderTextureFlag::RENDER_TARGET) ci.usage |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
  if (storage) ci.usage |= VK_IMAGE_USAGE_STORAGE_BIT;
  return ffxApiGetResourceVK(reinterpret_cast<void*>(vt->vk), ffxApiGetImageResourceDescriptionVK(vt->vk, ci, 0),
                             state);
}

void DestroyFsrContext() {
  for (std::future<ffxContext>* f : {&g_fsr.pending, &g_fsr.fg_pending}) {
    if (!f->valid()) continue;
    ffxContext c = f->get();
    if (c) g_fsr.destroy(&c, nullptr);
  }
  if (g_fsr.context || g_fsr.fg) WaitAll();
  if (g_fsr.context) g_fsr.destroy(&g_fsr.context, nullptr);
  if (g_fsr.fg) g_fsr.destroy(&g_fsr.fg, nullptr);
  g_fsr.context = nullptr;
  g_fsr.fg = nullptr;
}

enum class Ctx { kReady, kPending, kFailed };

// Recoge un contexto creado en segundo plano o lanza su creación. `make` lo crea (en otro hilo).
template <typename Make>
Ctx EnsureAsync(ffxContext& context, uint32_t (&size)[4], std::future<ffxContext>& pending, uint32_t (&pending_size)[4],
                bool& failed, const TemporalPlan& p, Make make) {
  const uint32_t want[4] = {p.rw, p.rh, p.ow, p.oh};
  if (context && std::equal(want, want + 4, size)) return Ctx::kReady;
  if (failed) return Ctx::kFailed;
  if (pending.valid()) {
    if (pending.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return Ctx::kPending;
    ffxContext made = pending.get();
    if (!made) {
      failed = true;
      return Ctx::kFailed;
    }
    if (std::equal(want, want + 4, pending_size)) {
      if (context) {
        for (Slot& slot : g.slots) WaitSlot(slot);  // (se está grabando una lista: no soltar lo retirado)
        g_fsr.destroy(&context, nullptr);
      }
      context = made;
      std::copy(want, want + 4, size);
      return Ctx::kReady;
    }
    g_fsr.destroy(&made, nullptr);  // tamaño viejo: se crea de nuevo
  }
  std::copy(want, want + 4, pending_size);
  // Cargar la DLL (y consultar sus versiones) también tarda: todo en segundo plano.
  REXLOG_WARN("AC6 FidelityFX: contexto {}x{} -> {}x{} pedido en segundo plano", p.rw, p.rh, p.ow, p.oh);
  pending = std::async(std::launch::async, [make](uint32_t rw, uint32_t rh, uint32_t ow, uint32_t oh) -> ffxContext {
    const bool loaded = LoadFsrVk();
    REXLOG_WARN("AC6 FidelityFX: biblioteca {}", loaded ? "cargada" : "no disponible");
    return loaded ? make(rw, rh, ow, oh) : nullptr;
  }, p.rw, p.rh, p.ow, p.oh);
  return Ctx::kPending;
}

ffxContext CreateFsrContext(uint32_t rw, uint32_t rh, uint32_t ow, uint32_t oh) {
  ffxCreateContextDescUpscale create = {};
  create.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE;
  create.flags = FFX_UPSCALE_ENABLE_DEPTH_INVERTED | FFX_UPSCALE_ENABLE_DEPTH_INFINITE |
                 FFX_UPSCALE_ENABLE_NON_LINEAR_COLORSPACE;
  create.maxRenderSize = {rw, rh};
  create.maxUpscaleSize = {ow, oh};
  FfxBackend backend;
  create.header.pNext = backend.Fill(true);
  const auto start = std::chrono::steady_clock::now();
  ffxContext context = nullptr;
  const ffxReturnCode_t rc = g_fsr.create(&context, &create.header, nullptr);
  if (rc != FFX_API_RETURN_OK) {
    REXLOG_ERROR("AC6 reescalado Vulkan: no se pudo crear el contexto de FSR ({}) {}x{} -> {}x{}", uint32_t(rc), rw, rh,
                 ow, oh);
    return nullptr;
  }
  const char* name = "3.1";
  ffxQueryGetProviderVersion version = {};
  version.header.type = FFX_API_QUERY_DESC_TYPE_GET_PROVIDER_VERSION;
  if (g_fsr.query(&context, &version.header) == FFX_API_RETURN_OK && version.versionName) name = version.versionName;
  REXLOG_ERROR("AC6 reescalado activo (Vulkan): FSR {} {}x{} -> {}x{} (contexto creado en segundo plano en {:.0f} ms)",
               name, rw, rh, ow, oh,
               std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
  return context;
}

Ctx EnsureFsrContext(const TemporalPlan& p) {
  uint32_t size[4] = {g_fsr.rw, g_fsr.rh, g_fsr.ow, g_fsr.oh};
  const Ctx r = EnsureAsync(g_fsr.context, size, g_fsr.pending, g_fsr.pending_size, g_fsr.failed, p, CreateFsrContext);
  g_fsr.rw = size[0], g_fsr.rh = size[1], g_fsr.ow = size[2], g_fsr.oh = size[3];
  return r;
}

// E3: contexto de generación de cuadros (genera a una textura, sin swapchain de FidelityFX).
constexpr plume::RenderFormat kUpscaledFormat = plume::RenderFormat::R16G16B16A16_FLOAT;
ffxContext CreateFrameGeneration(uint32_t rw, uint32_t rh, uint32_t ow, uint32_t oh) {
  ffxCreateContextDescFrameGeneration create = {};
  create.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATION;
  create.flags = FFX_FRAMEGENERATION_ENABLE_DEPTH_INVERTED | FFX_FRAMEGENERATION_ENABLE_DEPTH_INFINITE;
  create.displaySize = {ow, oh};
  create.maxRenderSize = {rw, rh};
  create.backBufferFormat = FFX_API_SURFACE_FORMAT_R16G16B16A16_FLOAT;
  FfxBackend backend;
  create.header.pNext = backend.Fill(false);
  ffxContext context = nullptr;
  ffxReturnCode_t rc = g_fsr.create(&context, &create.header, nullptr);
  if (rc == FFX_API_RETURN_OK) {
    ffxConfigureDescFrameGeneration configure = {};
    configure.header.type = FFX_API_CONFIGURE_DESC_TYPE_FRAMEGENERATION;
    configure.frameGenerationEnabled = true;
    configure.flags = FFX_FRAMEGENERATION_FLAG_NO_SWAPCHAIN_CONTEXT_NOTIFY;
    configure.generationRect = {0, 0, int32_t(ow), int32_t(oh)};
    rc = g_fsr.configure(&context, &configure.header);
  }
  if (rc != FFX_API_RETURN_OK) {
    if (context) g_fsr.destroy(&context, nullptr);
    REXLOG_ERROR("AC6 generación de cuadros (Vulkan): no disponible ({})", uint32_t(rc));
    return nullptr;
  }
  const char* name = "3.1";
  ffxQueryGetProviderVersion version = {};
  version.header.type = FFX_API_QUERY_DESC_TYPE_GET_PROVIDER_VERSION;
  if (g_fsr.query(&context, &version.header) == FFX_API_RETURN_OK && version.versionName) name = version.versionName;
  REXLOG_ERROR("AC6 generación de cuadros activa (Vulkan): FSR {} {}x{} -> {}x{}", name, rw, rh, ow, oh);
  return context;
}

bool EnsureFrameGeneration(const TemporalPlan& p) {
  uint32_t size[4] = {g_fsr.fg_rw, g_fsr.fg_rh, g_fsr.fg_ow, g_fsr.fg_oh};
  const Ctx r =
      EnsureAsync(g_fsr.fg, size, g_fsr.fg_pending, g_fsr.fg_pending_size, g_fsr.fg_failed, p, CreateFrameGeneration);
  g_fsr.fg_rw = size[0], g_fsr.fg_rh = size[1], g_fsr.fg_ow = size[2], g_fsr.fg_oh = size[3];
  return r == Ctx::kReady;
}

struct Up {
  bool tried = false, ok = false;
  plume::RenderDescriptorRange motion_ranges[5], overlay_ranges[4], nis_ranges[4];
  std::unique_ptr<plume::RenderShader> full_vs, motion_ps, overlay_ps, nis_cs;
  std::unique_ptr<plume::RenderPipelineLayout> motion_layout, overlay_layout, nis_layout;
  std::unique_ptr<plume::RenderPipeline> motion_pipeline, overlay_pipeline, nis_pipeline;
  std::unique_ptr<plume::RenderDescriptorSet> motion_set, overlay_set, nis_set[kSlots];
  std::unique_ptr<plume::RenderBuffer> matrices, ramp, nis_cb[kSlots];
  float* matrices_map = nullptr;
  uint32_t* ramp_map = nullptr;
  void* nis_cb_map[kSlots] = {};
  Intermediate scene, depth, ids, hud, mv, mask, upscaled, composed, nis_out;
  std::unique_ptr<plume::RenderFramebuffer> motion_fb;
  // Lo que tienen escrito los conjuntos de descriptores (si cambia, se reescriben tras esperar a la GPU).
  const void* bound_motion[6] = {};
  const void* bound_overlay[2] = {};
  const void* bound_nis[2] = {};
  bool nis_failed = false;
  // E3: cuadro intermedio (salida de FidelityFX) y con la interfaz encima.
  Intermediate generated, presented;
  std::unique_ptr<plume::RenderDescriptorSet> generated_set, fallback_set;
  const void* bound_generated[2] = {};
  const void* bound_fallback[1] = {};
  uint64_t fg_frame = 0, fg_last_frame = ~0ull, fg_generated = 0;
  // Último cuadro reescalado: si el presentador lo vuelve a pintar (o pinta el intermedio y luego el real), se
  // reutiliza en vez de leer la imagen sin reescalar.
  uint64_t last_token = 0;
  Intermediate* last_real = nullptr;
  Intermediate* last_generated = nullptr;
};
Up g_up;

const char* kMotionPs =
    "[[vk::binding(0, 0)]] Texture2D<float> ac6_depth : register(t0, space0);\n"
    "[[vk::binding(1, 0)]] Texture2D<float4> ac6_final : register(t1, space0);\n"
    "[[vk::binding(2, 0)]] Texture2D<float4> ac6_prehud : register(t2, space0);\n"
    "[[vk::binding(3, 0)]] Texture2D<float2> ac6_ids : register(t3, space0);\n"
    "[[vk::binding(4, 0)]] StructuredBuffer<float4> ac6_matrices : register(t4, space0);\n"
    "struct C { float4 reproj[4]; float2 jitter_ndc; float2 inv_size; uint2 size; float near_depth; uint has_prehud;\n"
    "           uint objects; uint base; };\n"
    "[[vk::push_constant]] C g_C;\n"
    "float2 Motion(float2 ndc, float z, float4 r0, float4 r1, float4 r2, float4 r3) {\n"
    "  float4 p = ndc.x * r0 + ndc.y * r1 + z * r2 + r3;\n"
    "  if (p.w <= 0.000001) return 0.0;\n"
    "  return (p.xy / p.w - ndc) * float2(0.5, -0.5);\n"
    "}\n"
    "struct O { float2 mv : SV_Target0; float mask : SV_Target1; };\n"
    "O main(float4 pos : SV_Position) {\n"
    "  uint2 id = uint2(pos.xy);\n"
    "  float2 uv = (float2(id) + 0.5) * g_C.inv_size;\n"
    "  float2 ndc = float2(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0) - g_C.jitter_ndc;\n"
    "  float z = ac6_depth.Load(int3(id, 0));\n"
    "  float2 mv = 0.0;\n"
    "  uint object = 0;\n"
    "  if (g_C.objects != 0 && g_C.near_depth >= 0.0) {\n"
    "    float2 o = ac6_ids.Load(int3(id, 0));\n"
    "    if (o.x > 0.5 && o.x < float(g_C.objects) + 0.5 && abs(o.y - z) <= 0.03 * max(o.y, z)) object = uint(o.x + 0.5);\n"
    "  }\n"
    "  if (object != 0) {\n"
    "    uint m = g_C.base + (object - 1) * 4;\n"
    "    mv = Motion(ndc, z, ac6_matrices[m], ac6_matrices[m + 1], ac6_matrices[m + 2], ac6_matrices[m + 3]);\n"
    "    if (any(abs(mv) > 0.25)) mv = 0.0;\n"
    "  } else if (z < g_C.near_depth) {\n"
    "    mv = Motion(ndc, z, g_C.reproj[0], g_C.reproj[1], g_C.reproj[2], g_C.reproj[3]);\n"
    "  }\n"
    "  float mask = 0.0;\n"
    "  if (g_C.has_prehud != 0) {\n"
    "    float3 d = abs(ac6_final.Load(int3(id, 0)).rgb - ac6_prehud.Load(int3(id, 0)).rgb);\n"
    "    if (max(d.x, max(d.y, d.z)) > 3.0 / 255.0) { mask = 1.0; mv = 0.0; }\n"
    "  }\n"
    "  O o;\n"
    "  o.mv = mv;\n"
    "  o.mask = mask;\n"
    "  return o;\n"
    "}\n";

// La interfaz (premultiplicada, transmitancia en alfa) sobre la escena reescalada y la gamma del juego, con la
// misma cuenta que ac6_fsr_compose y apply_gamma_table/pwl.
const char* kOverlayPs =
    "[[vk::binding(0, 0)]] Texture2D<float4> g_Scene : register(t0, space0);\n"
    "[[vk::binding(1, 0)]] Texture2D<float4> g_Hud : register(t1, space0);\n"
    "[[vk::binding(2, 0)]] SamplerState g_Linear : register(s0, space0);\n"
    "[[vk::binding(3, 0)]] StructuredBuffer<uint> g_Ramp : register(t2, space0);\n"
    "struct P { uint2 size; uint base; uint pwl; uint hud; }; [[vk::push_constant]] P g_P;\n"
    "float4 main(float4 pos : SV_Position) : SV_Target {\n"
    "  float3 c = g_Scene.SampleLevel(g_Linear, pos.xy / float2(g_P.size), 0.0).rgb;\n"
    "  if (g_P.hud != 0) {\n"
    "    float4 h = g_Hud.SampleLevel(g_Linear, pos.xy / float2(g_P.size), 0.0);\n"
    "    c = c * h.a + h.rgb;\n"
    "  }\n"
    "  c = saturate(c);\n"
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

bool InitUp() {
  if (g_up.tried) return g_up.ok;
  g_up.tried = true;
  using T = plume::RenderDescriptorRangeType;
  for (uint32_t i = 0; i < 4; ++i) g_up.motion_ranges[i] = plume::RenderDescriptorRange(T::TEXTURE, i, 1);
  g_up.motion_ranges[4] = plume::RenderDescriptorRange(T::STRUCTURED_BUFFER, 4, 1);
  g_up.overlay_ranges[0] = plume::RenderDescriptorRange(T::TEXTURE, 0, 1);
  g_up.overlay_ranges[1] = plume::RenderDescriptorRange(T::TEXTURE, 1, 1);
  g_up.overlay_ranges[2] = plume::RenderDescriptorRange(T::SAMPLER, 2, 1, &g.linear_clamp_ptr);
  g_up.overlay_ranges[3] = plume::RenderDescriptorRange(T::STRUCTURED_BUFFER, 3, 1);
  g_up.nis_ranges[0] = plume::RenderDescriptorRange(T::SAMPLER, 0, 1, &g.linear_clamp_ptr);
  g_up.nis_ranges[1] = plume::RenderDescriptorRange(T::TEXTURE, 1, 1);
  g_up.nis_ranges[2] = plume::RenderDescriptorRange(T::READ_WRITE_TEXTURE, 2, 1);
  g_up.nis_ranges[3] = plume::RenderDescriptorRange(T::CONSTANT_BUFFER, 3, 1);
  const plume::RenderDescriptorSetDesc motion_set(g_up.motion_ranges, 5), overlay_set(g_up.overlay_ranges, 4),
      nis_set(g_up.nis_ranges, 4);
  const plume::RenderPushConstantRange motion_push(0, 0, 0, 112, plume::RenderShaderStageFlag::PIXEL);
  const plume::RenderPushConstantRange overlay_push(0, 0, 0, 20, plume::RenderShaderStageFlag::PIXEL);
  g_up.motion_layout = g.device->createPipelineLayout(plume::RenderPipelineLayoutDesc(&motion_push, 1, &motion_set, 1, false, true));
  g_up.overlay_layout = g.device->createPipelineLayout(plume::RenderPipelineLayoutDesc(&overlay_push, 1, &overlay_set, 1, false, true));
  g_up.nis_layout = g.device->createPipelineLayout(plume::RenderPipelineLayoutDesc(nullptr, 0, &nis_set, 1, false, false));
  g_up.motion_set = g.device->createDescriptorSet(motion_set);
  g_up.overlay_set = g.device->createDescriptorSet(overlay_set);
  g_up.generated_set = g.device->createDescriptorSet(overlay_set);
  g_up.fallback_set = g.device->createDescriptorSet(overlay_set);
  for (uint32_t i = 0; i < kSlots; ++i) g_up.nis_set[i] = g.device->createDescriptorSet(nis_set);
  g_up.full_vs = Hlsl(
      "float4 main(uint id : SV_VertexID) : SV_Position {\n"
      "  float2 t = float2((id << 1) & 2, id & 2);\n"
      "  return float4(t * 2.0 - 1.0, 0.0, 1.0);\n"
      "}\n",
      false);
  g_up.motion_ps = Hlsl(kMotionPs, true);
  g_up.overlay_ps = Hlsl(kOverlayPs, true);
  if (!g_up.full_vs || !g_up.motion_layout || !g_up.overlay_layout || !g_up.motion_set || !g_up.overlay_set || !g_up.motion_ps ||
      !g_up.overlay_ps)
    return false;
  const uint64_t matrix_bytes = uint64_t(kSlots) * kMaxObjectMatrices * 64;
  g_up.matrices = g.device->createBuffer(plume::RenderBufferDesc::UploadBuffer(matrix_bytes, plume::RenderBufferFlag::STORAGE));
  g_up.matrices_map = g_up.matrices ? static_cast<float*>(g_up.matrices->map()) : nullptr;
  const uint64_t ramp_bytes = uint64_t(kSlots) * kRampWords * 4;
  g_up.ramp = g.device->createBuffer(plume::RenderBufferDesc::UploadBuffer(ramp_bytes, plume::RenderBufferFlag::STORAGE));
  g_up.ramp_map = g_up.ramp ? static_cast<uint32_t*>(g_up.ramp->map()) : nullptr;
  if (!g_up.matrices_map || !g_up.ramp_map) return false;
  const plume::RenderBufferStructuredView matrix_view(16), ramp_view(4);
  g_up.motion_set->setBuffer(4, g_up.matrices.get(), matrix_bytes, &matrix_view);
  g_up.overlay_set->setBuffer(3, g_up.ramp.get(), ramp_bytes, &ramp_view);
  if (g_up.generated_set) g_up.generated_set->setBuffer(3, g_up.ramp.get(), ramp_bytes, &ramp_view);
  if (g_up.fallback_set) g_up.fallback_set->setBuffer(3, g_up.ramp.get(), ramp_bytes, &ramp_view);
  {
    plume::RenderGraphicsPipelineDesc d;
    d.pipelineLayout = g_up.motion_layout.get();
    d.vertexShader = g_up.full_vs.get();
    d.pixelShader = g_up.motion_ps.get();
    d.primitiveTopology = plume::RenderPrimitiveTopology::TRIANGLE_LIST;
    d.cullMode = plume::RenderCullMode::NONE;
    d.renderTargetCount = 2;
    d.renderTargetFormat[0] = plume::RenderFormat::R16G16_FLOAT;
    d.renderTargetFormat[1] = plume::RenderFormat::R8_UNORM;
    d.renderTargetBlend[0] = plume::RenderBlendDesc::Copy();
    d.renderTargetBlend[1] = plume::RenderBlendDesc::Copy();
    g_up.motion_pipeline = g.device->createGraphicsPipeline(d);
    d.pipelineLayout = g_up.overlay_layout.get();
    d.pixelShader = g_up.overlay_ps.get();
    d.renderTargetCount = 1;
    d.renderTargetFormat[0] = kIntermediateFormat;
    g_up.overlay_pipeline = g.device->createGraphicsPipeline(d);
  }
  if (!g_up.motion_pipeline || !g_up.overlay_pipeline) return false;
  // NIS (cómputo; SPIR-V generado en shaders/ac6_nis_vk_cs.h).
  g_up.nis_cs = g.device->createShader(kAc6NisVkCs, sizeof(kAc6NisVkCs), "main", plume::RenderShaderFormat::SPIRV);
  if (g_up.nis_cs && g_up.nis_layout) {
    g_up.nis_pipeline = g.device->createComputePipeline(
        plume::RenderComputePipelineDesc(g_up.nis_layout.get(), g_up.nis_cs.get(), 256, 1, 1));
  }
  for (uint32_t i = 0; i < kSlots && g_up.nis_pipeline; ++i) {
    g_up.nis_cb[i] = g.device->createBuffer(plume::RenderBufferDesc::UploadBuffer(256, plume::RenderBufferFlag::CONSTANT));
    g_up.nis_cb_map[i] = g_up.nis_cb[i] ? g_up.nis_cb[i]->map() : nullptr;
    if (!g_up.nis_cb_map[i] || !g_up.nis_set[i]) {
      g_up.nis_pipeline.reset();
      break;
    }
    g_up.nis_set[i]->setBuffer(3, g_up.nis_cb[i].get(), 256);
  }
  g_up.nis_failed = !g_up.nis_pipeline;
  g_up.ok = true;
  return true;
}

// Copia una imagen del anillo (en GENERAL) a una textura propia, que queda en SHADER_READ.
Intermediate* CopyRing(plume::RenderCommandList& list, Intermediate& dst, plume::RenderTexture* src, uint32_t w,
                       uint32_t h, plume::RenderFormat format) {
  if (!EnsureTarget(dst, w, h, format)) return nullptr;
  list.barriers(plume::RenderBarrierStage::COPY,
                plume::RenderTextureBarrier(dst.texture.get(), plume::RenderTextureLayout::COPY_DEST));
  static_cast<plume::VulkanTexture*>(src)->textureLayout = plume::RenderTextureLayout::GENERAL;
  list.copyTextureRegion(plume::RenderTextureCopyLocation::Subresource(dst.texture.get()),
                         plume::RenderTextureCopyLocation::Subresource(src));
  list.barriers(plume::RenderBarrierStage::GRAPHICS,
                plume::RenderTextureBarrier(dst.texture.get(), plume::RenderTextureLayout::SHADER_READ));
  return &dst;
}

// Los conjuntos de descriptores se escriben de nuevo solo si cambió alguna textura (tras esperar a la GPU).
template <size_t N>
bool Rebind(const void* (&bound)[N], std::initializer_list<const void*> now) {
  size_t i = 0;
  bool changed = false;
  for (const void* p : now) changed |= bound[i++] != p;
  if (!changed) return false;
  // Solo esperar a los envíos anteriores: lo retirado mientras se graba esta lista puede seguir en uso en ella y se
  // suelta cuando termine (ver Retired::after).
  for (Slot& slot : g.slots) WaitSlot(slot);
  i = 0;
  for (const void* p : now) bound[i++] = p;
  return true;
}

// Resultado del reescalado: el cuadro real y, con generación de cuadros, el intermedio (los dos con interfaz y gamma).
struct UpResult {
  Intermediate* real = nullptr;
  Intermediate* generated = nullptr;
};

struct MovieInterpolation {
  bool tried = false, ready = false;
  uint64_t history_token = 0;
  Intermediate history, motion, midpoint;
  std::unique_ptr<plume::RenderPipelineLayout> layout;
  std::unique_ptr<plume::RenderPipeline> motion_pipeline, midpoint_pipeline;
  std::unique_ptr<plume::RenderDescriptorSet> motion_set[kSlots], midpoint_set[kSlots];
  uint64_t generated = 0, offered = 0;
  std::chrono::steady_clock::time_point last_log{};
} g_movie;

bool InitMovieInterpolation() {
  if (g_movie.tried) return g_movie.ready;
  g_movie.tried = true;
  if (!InitUp()) return false;
  using T = plume::RenderDescriptorRangeType;
  const plume::RenderDescriptorRange ranges[] = {
      {T::TEXTURE, 0, 1}, {T::TEXTURE, 1, 1}, {T::TEXTURE, 2, 1},
      {T::SAMPLER, 3, 1, &g.linear_clamp_ptr}};
  const plume::RenderDescriptorSetDesc set(ranges, 4);
  const plume::RenderPushConstantRange push(0, 0, 0, 16, plume::RenderShaderStageFlag::PIXEL);
  g_movie.layout = g.device->createPipelineLayout(plume::RenderPipelineLayoutDesc(&push, 1, &set, 1, false, true));
  const std::string motion_source = std::string("#define AC6_MOVIE_MOTION\n") + kMovieInterpolationHlsl;
  auto motion_ps = Hlsl(motion_source.c_str(), true);
  auto midpoint_ps = Hlsl(kMovieInterpolationHlsl, true);
  if (!g_movie.layout || !motion_ps || !midpoint_ps) return false;
  plume::RenderGraphicsPipelineDesc desc;
  desc.pipelineLayout = g_movie.layout.get();
  desc.vertexShader = g_up.full_vs.get();
  desc.primitiveTopology = plume::RenderPrimitiveTopology::TRIANGLE_LIST;
  desc.cullMode = plume::RenderCullMode::NONE;
  desc.renderTargetCount = 1;
  desc.renderTargetBlend[0] = plume::RenderBlendDesc::Copy();
  desc.renderTargetFormat[0] = kUpscaledFormat;
  desc.pixelShader = motion_ps.get();
  g_movie.motion_pipeline = g.device->createGraphicsPipeline(desc);
  desc.renderTargetFormat[0] = kIntermediateFormat;
  desc.pixelShader = midpoint_ps.get();
  g_movie.midpoint_pipeline = g.device->createGraphicsPipeline(desc);
  if (!g_movie.motion_pipeline || !g_movie.midpoint_pipeline) return false;
  for (uint32_t i = 0; i < kSlots; ++i) {
    g_movie.motion_set[i] = g.device->createDescriptorSet(set);
    g_movie.midpoint_set[i] = g.device->createDescriptorSet(set);
    if (!g_movie.motion_set[i] || !g_movie.midpoint_set[i]) return false;
  }
  g_movie.ready = true;
  return true;
}

// Video del disco remasterizado (ac6_movie_hd): el cuadro HD del mismo número, subido a una textura propia. Va en
// lugar del cuadro del juego, sin el remaster por shader ni el reescalado (ya viene a más resolución).
Intermediate g_movie_hd;

Intermediate* MovieHdFrame(plume::RenderCommandList& list, Slot& s, uint64_t tag) {
  Intermediate* out = nullptr;
  ac6::movie_hd::Frame(tag, [&](const uint8_t* rgba, uint32_t w, uint32_t h, uint32_t pitch) {
    const uint64_t bytes = uint64_t(w) * h * 4;
    if (s.movie_bytes < bytes) {
      if (s.movie_up && s.movie_map) s.movie_up->unmap();
      s.movie_up.reset();
      s.movie_map = nullptr;
      s.movie_bytes = 0;
      s.movie_up = g.device->createBuffer(plume::RenderBufferDesc::UploadBuffer(bytes));
      s.movie_map = s.movie_up ? s.movie_up->map() : nullptr;
      if (s.movie_map) s.movie_bytes = bytes;
    }
    if (!s.movie_map) return;
    Intermediate* tex = EnsureTarget(g_movie_hd, w, h, plume::RenderFormat::R8G8B8A8_UNORM);
    if (!tex) return;
    for (uint32_t y = 0; y < h; ++y)
      std::memcpy(static_cast<uint8_t*>(s.movie_map) + size_t(y) * w * 4, rgba + size_t(y) * pitch, size_t(w) * 4);
    list.barriers(plume::RenderBarrierStage::COPY,
                  plume::RenderTextureBarrier(tex->texture.get(), plume::RenderTextureLayout::COPY_DEST));
    list.copyTextureRegion(plume::RenderTextureCopyLocation::Subresource(tex->texture.get()),
                           plume::RenderTextureCopyLocation::PlacedFootprint(s.movie_up.get(),
                                                                             plume::RenderFormat::R8G8B8A8_UNORM, w, h,
                                                                             1, w));
    list.barriers(plume::RenderBarrierStage::GRAPHICS,
                  plume::RenderTextureBarrier(tex->texture.get(), plume::RenderTextureLayout::SHADER_READ));
    out = tex;
  });
  return out;
}

// Remasterización del video del disco (ac6_movie_remaster.h): misma resolución, en coma flotante para que el
// degradado limpio llegue entero al reescalado.
struct MovieRemaster {
  bool tried = false, ready = false;
  Intermediate out;
  std::unique_ptr<plume::RenderPipelineLayout> layout;
  std::unique_ptr<plume::RenderPipeline> pipeline;
  std::unique_ptr<plume::RenderDescriptorSet> set[kSlots];
  uint64_t frames = 0;
} g_remaster_movie;

Intermediate* RemasterMovie(plume::RenderCommandList& list, Slot& slot, Intermediate& input) {
  auto& m = g_remaster_movie;
  if (!m.tried) {
    m.tried = true;
    if (!InitUp()) return nullptr;
    using T = plume::RenderDescriptorRangeType;
    const plume::RenderDescriptorRange ranges[] = {{T::TEXTURE, 0, 1}, {T::SAMPLER, 1, 1, &g.linear_clamp_ptr}};
    const plume::RenderDescriptorSetDesc set(ranges, 2);
    const plume::RenderPushConstantRange push(0, 0, 0, 16, plume::RenderShaderStageFlag::PIXEL);
    m.layout = g.device->createPipelineLayout(plume::RenderPipelineLayoutDesc(&push, 1, &set, 1, false, true));
    auto ps = Hlsl(kMovieRemasterHlsl, true);
    if (!m.layout || !ps) return nullptr;
    plume::RenderGraphicsPipelineDesc desc;
    desc.pipelineLayout = m.layout.get();
    desc.vertexShader = g_up.full_vs.get();
    desc.pixelShader = ps.get();
    desc.primitiveTopology = plume::RenderPrimitiveTopology::TRIANGLE_LIST;
    desc.cullMode = plume::RenderCullMode::NONE;
    desc.renderTargetCount = 1;
    desc.renderTargetBlend[0] = plume::RenderBlendDesc::Copy();
    desc.renderTargetFormat[0] = kUpscaledFormat;
    m.pipeline = g.device->createGraphicsPipeline(desc);
    if (!m.pipeline) return nullptr;
    for (uint32_t i = 0; i < kSlots; ++i)
      if (!(m.set[i] = g.device->createDescriptorSet(set))) return nullptr;
    m.ready = true;
    REXLOG_WARN("AC6 VK: remasterización de los videos del disco lista");
  }
  if (!m.ready) return nullptr;
  Intermediate* out = EnsureTarget(m.out, input.w, input.h, kUpscaledFormat);
  if (!out) return nullptr;
  plume::RenderDescriptorSet* set = m.set[uint32_t(&slot - g.slots)].get();
  set->setTexture(0, input.texture.get(), plume::RenderTextureLayout::SHADER_READ, input.view.get());
  const float push[] = {float(input.w), float(input.h), 1.0f, float(++m.frames % 64)};
  list.barriers(plume::RenderBarrierStage::GRAPHICS,
                plume::RenderTextureBarrier(out->texture.get(), plume::RenderTextureLayout::COLOR_WRITE));
  list.setFramebuffer(out->fb.get());
  list.setViewports(plume::RenderViewport(0, 0, float(out->w), float(out->h)));
  list.setScissors(plume::RenderRect(0, 0, int32_t(out->w), int32_t(out->h)));
  list.setPipeline(m.pipeline.get());
  list.setGraphicsPipelineLayout(m.layout.get());
  list.setGraphicsDescriptorSet(set, 0);
  list.setGraphicsPushConstants(0, push, 0, sizeof(push));
  list.drawInstanced(3, 1, 0, 0);
  list.setFramebuffer(nullptr);
  list.barriers(plume::RenderBarrierStage::GRAPHICS,
                plume::RenderTextureBarrier(out->texture.get(), plume::RenderTextureLayout::SHADER_READ));
  return out;
}

Intermediate* InterpolateMovie(plume::RenderCommandList& list, Slot& slot, Intermediate& current,
                               uint64_t token, bool generate) {
  ++g_movie.offered;
  if (!InitMovieInterpolation()) return nullptr;
  auto& previous = g_movie.history;
  const bool continuous = g_movie.history_token && token == g_movie.history_token + 1 &&
                          previous.w == current.w && previous.h == current.h && previous.format == current.format;
  if (!EnsureTarget(previous, current.w, current.h, current.format)) {
    g_movie.history_token = 0;
    return nullptr;
  }
  Intermediate* midpoint = nullptr;
  if (continuous && generate) {
    const uint32_t fw = (current.w + 23) / 24, fh = (current.h + 23) / 24;
    auto* motion = EnsureTarget(g_movie.motion, fw, fh, kUpscaledFormat);
    midpoint = EnsureTarget(g_movie.midpoint, current.w, current.h, kIntermediateFormat);
    if (motion && midpoint) {
      const float push[] = {float(current.w), float(current.h), float(fw), float(fh)};
      const uint32_t index = uint32_t(&slot - g.slots);
      const auto pass = [&](Intermediate& out, plume::RenderPipeline* pipeline,
                            plume::RenderDescriptorSet* set, Intermediate& field) {
        set->setTexture(0, previous.texture.get(), plume::RenderTextureLayout::SHADER_READ, previous.view.get());
        set->setTexture(1, current.texture.get(), plume::RenderTextureLayout::SHADER_READ, current.view.get());
        set->setTexture(2, field.texture.get(), plume::RenderTextureLayout::SHADER_READ, field.view.get());
        list.barriers(plume::RenderBarrierStage::GRAPHICS,
                      plume::RenderTextureBarrier(out.texture.get(), plume::RenderTextureLayout::COLOR_WRITE));
        list.setFramebuffer(out.fb.get());
        list.setViewports(plume::RenderViewport(0, 0, float(out.w), float(out.h)));
        list.setScissors(plume::RenderRect(0, 0, int32_t(out.w), int32_t(out.h)));
        list.setPipeline(pipeline);
        list.setGraphicsPipelineLayout(g_movie.layout.get());
        list.setGraphicsDescriptorSet(set, 0);
        list.setGraphicsPushConstants(0, push, 0, sizeof(push));
        list.drawInstanced(3, 1, 0, 0);
        list.setFramebuffer(nullptr);
        list.barriers(plume::RenderBarrierStage::GRAPHICS,
                      plume::RenderTextureBarrier(out.texture.get(), plume::RenderTextureLayout::SHADER_READ));
      };
      pass(*motion, g_movie.motion_pipeline.get(), g_movie.motion_set[index].get(), current);
      pass(*midpoint, g_movie.midpoint_pipeline.get(), g_movie.midpoint_set[index].get(), *motion);
      ++g_movie.generated;
    } else {
      midpoint = nullptr;
    }
  }
  list.barriers(plume::RenderBarrierStage::COPY,
                plume::RenderTextureBarrier(current.texture.get(), plume::RenderTextureLayout::COPY_SOURCE));
  list.barriers(plume::RenderBarrierStage::COPY,
                plume::RenderTextureBarrier(previous.texture.get(), plume::RenderTextureLayout::COPY_DEST));
  list.copyTextureRegion(plume::RenderTextureCopyLocation::Subresource(previous.texture.get()),
                         plume::RenderTextureCopyLocation::Subresource(current.texture.get()));
  list.barriers(plume::RenderBarrierStage::GRAPHICS,
                plume::RenderTextureBarrier(current.texture.get(), plume::RenderTextureLayout::SHADER_READ));
  list.barriers(plume::RenderBarrierStage::GRAPHICS,
                plume::RenderTextureBarrier(previous.texture.get(), plume::RenderTextureLayout::SHADER_READ));
  g_movie.history_token = token;
  return midpoint;
}

// La interfaz y la gamma encima de una escena reescalada (`scene`, en SHADER_READ) hacia `out`.
void Overlay(plume::RenderCommandList& list, plume::RenderDescriptorSet* set, Intermediate* out, const TemporalPlan& p,
             uint32_t slot, bool hud) {
  list.barriers(plume::RenderBarrierStage::GRAPHICS,
                plume::RenderTextureBarrier(out->texture.get(), plume::RenderTextureLayout::COLOR_WRITE));
  list.setFramebuffer(out->fb.get());
  list.setViewports(plume::RenderViewport(0, 0, float(p.ow), float(p.oh)));
  list.setScissors(plume::RenderRect(0, 0, int32_t(p.ow), int32_t(p.oh)));
  list.setPipeline(g_up.overlay_pipeline.get());
  list.setGraphicsPipelineLayout(g_up.overlay_layout.get());
  list.setGraphicsDescriptorSet(set, 0);
  const uint32_t overlay[5] = {p.ow, p.oh, slot * kRampWords, p.pwl ? 1u : 0u, hud ? 1u : 0u};
  list.setGraphicsPushConstants(0, overlay, 0, sizeof(overlay));
  list.drawInstanced(3, 1, 0, 0);
  list.setFramebuffer(nullptr);
  list.barriers(plume::RenderBarrierStage::GRAPHICS,
                plume::RenderTextureBarrier(out->texture.get(), plume::RenderTextureLayout::SHADER_READ));
}

// Reescala el cuadro según el plan. Devuelve las texturas que entran en la cadena de efectos (tamaño de salida).
UpResult RunUpscale(plume::RenderCommandList& list, Slot& s, const present::Source& src, const TemporalPlan& p,
                    Intermediate* input) {
  UpResult result;
  if (!InitUp()) return result;
  const uint32_t slot = uint32_t(&s - g.slots);
  if (p.mode == kNis) {
    if (g_up.nis_failed) return result;
    Intermediate* out = EnsureTarget(g_up.nis_out, p.ow, p.oh, plume::RenderFormat::R16G16B16A16_FLOAT, true);
    if (!out) return result;
    if (Rebind(g_up.bound_nis, {input->texture.get(), out->texture.get()})) {
      for (uint32_t i = 0; i < kSlots; ++i) {
        g_up.nis_set[i]->setTexture(1, input->texture.get(), plume::RenderTextureLayout::SHADER_READ, input->view.get());
        g_up.nis_set[i]->setTexture(2, out->texture.get(), plume::RenderTextureLayout::GENERAL, out->view.get());
      }
    }
    NISConfig config{};
    if (!NVScalerUpdateConfig(config, p.sharpness, 0, 0, p.rw, p.rh, p.rw, p.rh, 0, 0, p.ow, p.oh, p.ow, p.oh))
      return result;
    std::memcpy(g_up.nis_cb_map[slot], &config, std::min<size_t>(sizeof(config), 256));
    list.setFramebuffer(nullptr);
    list.barriers(plume::RenderBarrierStage::COMPUTE,
                  plume::RenderTextureBarrier(out->texture.get(), plume::RenderTextureLayout::GENERAL));
    list.setPipeline(g_up.nis_pipeline.get());
    list.setComputePipelineLayout(g_up.nis_layout.get());
    list.setComputeDescriptorSet(g_up.nis_set[slot].get(), 0);
    list.dispatch((p.ow + 31) / 32, (p.oh + 23) / 24, 1);
    list.barriers(plume::RenderBarrierStage::GRAPHICS,
                  plume::RenderTextureBarrier(out->texture.get(), plume::RenderTextureLayout::SHADER_READ));
    static uint64_t logged = 0;
    if (logged != (uint64_t(p.rw) << 48 | uint64_t(p.rh) << 32 | p.ow << 16 | p.oh)) {
      logged = uint64_t(p.rw) << 48 | uint64_t(p.rh) << 32 | p.ow << 16 | p.oh;
      REXLOG_ERROR("AC6 reescalado activo (Vulkan): NIS {}x{} -> {}x{}", p.rw, p.rh, p.ow, p.oh);
    }
    result.real = out;
    return result;
  }
  if (p.mode != kFsr3 && p.mode != kDlss && p.mode != kXess) return result;
  bool created = false;  // DLSS/XeSS se acaban de crear: historial nuevo
  Ctx ctx = Ctx::kFailed;
  if (p.mode == kFsr3) {
    ctx = EnsureFsrContext(p);
  } else {
    switch (upscalers::Prepare(p.mode, g.device,
                               reinterpret_cast<upscalers::VkHandle>(static_cast<plume::VulkanCommandList&>(list).vk),
                               p.rw, p.rh, p.ow, p.oh, created)) {
      case upscalers::Status::kReady: ctx = Ctx::kReady; break;
      case upscalers::Status::kPending: ctx = Ctx::kPending; break;
      default: ctx = Ctx::kFailed; break;
    }
  }
  if (ctx == Ctx::kFailed) return result;
  if (ctx == Ctx::kPending) {
    // Mientras FidelityFX prepara el contexto en segundo plano: la imagen del cuadro con reescalado bilineal y
    // la gamma del juego (sin tirón al empezar).
    Intermediate* composed = EnsureTarget(g_up.composed, p.ow, p.oh, kIntermediateFormat);
    if (!composed || !g_up.fallback_set) return result;
    if (Rebind(g_up.bound_fallback, {input->texture.get()})) {
      g_up.fallback_set->setTexture(0, input->texture.get(), plume::RenderTextureLayout::SHADER_READ, input->view.get());
      g_up.fallback_set->setTexture(1, input->texture.get(), plume::RenderTextureLayout::SHADER_READ, input->view.get());
    }
    uint32_t* ramp = g_up.ramp_map + size_t(slot) * kRampWords;
    present::GammaRamp(ramp, ramp + 256);
    Overlay(list, g_up.fallback_set.get(), composed, p, slot, false);
    result.real = composed;
    return result;
  }
  // Escena: sin interfaz (vuelo, con la interfaz aparte) o la imagen del cuadro (menús, con la
  // máscara de lo que cambia respecto a la escena previa a la interfaz si la hay).
  auto fits = [&](plume::RenderTexture* t, uint32_t w, uint32_t h) { return t && w == p.rw && h == p.rh; };
  const bool split = fits(src.prehud, src.fsr_width, src.fsr_height) && src.hud;
  const bool have_prehud = !split && fits(src.prehud, src.fsr_width, src.fsr_height);
  if (!split && (input->w != p.rw || input->h != p.rh)) return result;
  const plume::RenderFormat scene_format =
      src.prehud_ten_bits ? plume::RenderFormat::R10G10B10A2_UNORM : plume::RenderFormat::R8G8B8A8_UNORM;
  Intermediate* prehud = split || have_prehud ? CopyRing(list, g_up.scene, src.prehud, p.rw, p.rh, scene_format) : nullptr;
  Intermediate* scene = split ? prehud : input;
  const bool have_depth = p.have_depth && src.depth;
  Intermediate* depth = have_depth ? CopyRing(list, g_up.depth, src.depth, p.rw, p.rh, plume::RenderFormat::R32_FLOAT)
                                   : EnsureTarget(g_up.depth, p.rw, p.rh, plume::RenderFormat::R32_FLOAT);
  Intermediate* ids = src.ids && have_depth
                          ? CopyRing(list, g_up.ids, src.ids, p.rw, p.rh, plume::RenderFormat::R32G32_FLOAT)
                          : EnsureTarget(g_up.ids, p.rw, p.rh, plume::RenderFormat::R32G32_FLOAT);
  Intermediate* hud =
      split ? CopyRing(list, g_up.hud, src.hud, src.hud_width, src.hud_height, plume::RenderFormat::R8G8B8A8_UNORM)
            : nullptr;
  Intermediate* mv = EnsureTarget(g_up.mv, p.rw, p.rh, plume::RenderFormat::R16G16_FLOAT);
  Intermediate* mask = EnsureTarget(g_up.mask, p.rw, p.rh, plume::RenderFormat::R8_UNORM);
  Intermediate* upscaled = EnsureTarget(g_up.upscaled, p.ow, p.oh, kUpscaledFormat, true);
  Intermediate* composed = EnsureTarget(g_up.composed, p.ow, p.oh, kIntermediateFormat);
  if (!scene || (split && !prehud) || (have_prehud && !prehud) || !depth || !ids || (split && !hud) || !mv || !mask ||
      !upscaled || !composed)
    return result;
  if (!have_depth || !src.ids || !have_depth) {
    // Sin profundidad (menús) o sin números: contenido indiferente, pero en un layout legible.
    if (!have_depth)
      list.barriers(plume::RenderBarrierStage::GRAPHICS,
                    plume::RenderTextureBarrier(depth->texture.get(), plume::RenderTextureLayout::SHADER_READ));
    if (!src.ids || !have_depth)
      list.barriers(plume::RenderBarrierStage::GRAPHICS,
                    plume::RenderTextureBarrier(ids->texture.get(), plume::RenderTextureLayout::SHADER_READ));
  }
  Intermediate* mask_source = prehud ? prehud : scene;
  if (Rebind(g_up.bound_motion,
             {depth->texture.get(), scene->texture.get(), mask_source->texture.get(), ids->texture.get(),
              mv->texture.get(), mask->texture.get()})) {
    g_up.motion_set->setTexture(0, depth->texture.get(), plume::RenderTextureLayout::SHADER_READ, depth->view.get());
    g_up.motion_set->setTexture(1, scene->texture.get(), plume::RenderTextureLayout::SHADER_READ, scene->view.get());
    g_up.motion_set->setTexture(2, mask_source->texture.get(), plume::RenderTextureLayout::SHADER_READ,
                                mask_source->view.get());
    g_up.motion_set->setTexture(3, ids->texture.get(), plume::RenderTextureLayout::SHADER_READ, ids->view.get());
    const plume::RenderTexture* targets[2] = {mv->texture.get(), mask->texture.get()};
    g_up.motion_fb = g.device->createFramebuffer(plume::RenderFramebufferDesc(targets, 2));
    if (!g_up.motion_fb) return result;
  }
  plume::RenderTexture* hud_texture = hud ? hud->texture.get() : upscaled->texture.get();
  plume::RenderTextureView* hud_view = hud ? hud->view.get() : upscaled->view.get();
  if (Rebind(g_up.bound_overlay, {upscaled->texture.get(), hud_texture})) {
    g_up.overlay_set->setTexture(0, upscaled->texture.get(), plume::RenderTextureLayout::SHADER_READ, upscaled->view.get());
    g_up.overlay_set->setTexture(1, hud_texture, plume::RenderTextureLayout::SHADER_READ, hud_view);
  }
  // Vectores de movimiento y máscara.
  const uint32_t objects = uint32_t(std::min<size_t>(p.matrices.size() / 16, kMaxObjectMatrices));
  float* matrices = g_up.matrices_map + size_t(slot) * kMaxObjectMatrices * 16;
  if (objects) std::memcpy(matrices, p.matrices.data(), size_t(objects) * 64);
  uint32_t push[28] = {};
  std::memcpy(push, p.constants, 25 * 4);
  if (!have_depth) reinterpret_cast<float*>(push)[22] = -1.0f;  // todos los vectores a cero
  push[23] = have_prehud ? 1u : 0u;  // menús: la interfaz (lo que cambia respecto a la escena) va enmascarada
  push[24] = have_depth && src.ids ? std::min<uint32_t>(p.constants[24], objects) : 0u;
  push[25] = slot * kMaxObjectMatrices * 4;  // base en float4
  list.barriers(plume::RenderBarrierStage::GRAPHICS,
                {plume::RenderTextureBarrier(mv->texture.get(), plume::RenderTextureLayout::COLOR_WRITE),
                 plume::RenderTextureBarrier(mask->texture.get(), plume::RenderTextureLayout::COLOR_WRITE)});
  list.setFramebuffer(g_up.motion_fb.get());
  {
    // plume crea el pipeline con un viewport por destino (dos): hay que darlos todos.
    const plume::RenderViewport viewports[2] = {plume::RenderViewport(0, 0, float(p.rw), float(p.rh)),
                                                plume::RenderViewport(0, 0, float(p.rw), float(p.rh))};
    const plume::RenderRect scissors[2] = {plume::RenderRect(0, 0, int32_t(p.rw), int32_t(p.rh)),
                                           plume::RenderRect(0, 0, int32_t(p.rw), int32_t(p.rh))};
    list.setViewports(viewports, 2);
    list.setScissors(scissors, 2);
  }
  list.setPipeline(g_up.motion_pipeline.get());
  list.setGraphicsPipelineLayout(g_up.motion_layout.get());
  list.setGraphicsDescriptorSet(g_up.motion_set.get(), 0);
  list.setGraphicsPushConstants(0, push, 0, 112);
  list.drawInstanced(3, 1, 0, 0);
  list.setFramebuffer(nullptr);
  list.barriers(plume::RenderBarrierStage::COMPUTE,
                {plume::RenderTextureBarrier(mv->texture.get(), plume::RenderTextureLayout::SHADER_READ),
                 plume::RenderTextureBarrier(mask->texture.get(), plume::RenderTextureLayout::SHADER_READ),
                 plume::RenderTextureBarrier(upscaled->texture.get(), plume::RenderTextureLayout::GENERAL)});
  const bool reset = p.reset || !have_depth || created;
  if (p.mode != kFsr3) {
    // DLSS o XeSS (Vulkan): las mismas entradas que FSR 3.1.
    auto image = [](Intermediate* m) {
      auto* t = static_cast<plume::VulkanTexture*>(m->texture.get());
      return upscalers::Image{reinterpret_cast<upscalers::VkHandle>(t->vk),
                              reinterpret_cast<upscalers::VkHandle>(static_cast<plume::VulkanTextureView*>(m->view.get())->vk),
                              uint32_t(t->imageFormat), m->w, m->h};
    };
    upscalers::Inputs in;
    in.color = image(scene);
    in.depth = image(depth);
    in.motion = image(mv);
    in.mask = image(mask);
    in.output = image(upscaled);
    in.jx = p.jx;
    in.jy = p.jy;
    in.dt = p.dt;
    in.reset = reset;
    if (!upscalers::Dispatch(p.mode, reinterpret_cast<upscalers::VkHandle>(static_cast<plume::VulkanCommandList&>(list).vk), in))
      return result;
  } else {
    // FSR 3.1 (Vulkan).
    ffxDispatchDescUpscale u = {};
    u.header.type = FFX_API_DISPATCH_DESC_TYPE_UPSCALE;
    u.commandList = static_cast<plume::VulkanCommandList&>(list).vk;
    u.color = FfxRes(scene->texture.get(), FFX_API_RESOURCE_STATE_COMPUTE_READ, false);
    u.depth = FfxRes(depth->texture.get(), FFX_API_RESOURCE_STATE_COMPUTE_READ, false);
    u.motionVectors = FfxRes(mv->texture.get(), FFX_API_RESOURCE_STATE_COMPUTE_READ, false);
    u.transparencyAndComposition = FfxRes(mask->texture.get(), FFX_API_RESOURCE_STATE_COMPUTE_READ, false);
    u.output = FfxRes(upscaled->texture.get(), FFX_API_RESOURCE_STATE_UNORDERED_ACCESS, true);
    // Igual que el ejemplo de AMD: la cámara se desplaza +j y FSR recibe -j.
    u.jitterOffset = {-p.jx, -p.jy};
    u.motionVectorScale = {float(p.rw), float(p.rh)};
    u.renderSize = {p.rw, p.rh};
    u.upscaleSize = {p.ow, p.oh};
    u.enableSharpening = p.sharpness > 0.0f;
    u.sharpness = p.sharpness;
    u.frameTimeDelta = p.dt;
    u.preExposure = 1.0f;
    u.reset = reset;
    u.cameraNear = 1.0f;
    u.cameraFar = 1.0e6f;
    u.cameraFovAngleVertical = p.fov;
    u.viewSpaceToMetersFactor = 1.0f;
    u.flags = 0;
    const ffxReturnCode_t rc = g_fsr.dispatch(&g_fsr.context, &u.header);
    if (rc != FFX_API_RETURN_OK) {
      static bool logged = false;
      if (!logged) {
        logged = true;
        REXLOG_ERROR("AC6 reescalado Vulkan: ffxDispatch falló ({})", uint32_t(rc));
      }
    }
  }
  // La interfaz y la gamma encima.
  uint32_t* ramp = g_up.ramp_map + size_t(slot) * kRampWords;
  present::GammaRamp(ramp, ramp + 256);
  list.barriers(plume::RenderBarrierStage::GRAPHICS,
                plume::RenderTextureBarrier(upscaled->texture.get(), plume::RenderTextureLayout::SHADER_READ));
  Overlay(list, g_up.overlay_set.get(), composed, p, slot, split);
  result.real = composed;

  // E3: cuadro intermedio (entre el anterior y este), con la interfaz de este cuadro.
  {
    static int last = -1;
    const int now = int(p.mode) * 4 + (p.generate ? 2 : 0) + (have_depth ? 1 : 0);
    if (now != last && (p.generate || last >= 0)) {
      last = now;
      REXLOG_WARN("AC6 generación de cuadros (composición): modo {}, pedida {}, profundidad {}", p.mode, p.generate,
                  have_depth);
    }
  }
  if (p.generate && have_depth && EnsureFrameGeneration(p)) {
    Intermediate* generated = EnsureTarget(g_up.generated, p.ow, p.oh, kUpscaledFormat, true);
    Intermediate* presented = EnsureTarget(g_up.presented, p.ow, p.oh, kIntermediateFormat);
    if (generated && presented) {
      if (Rebind(g_up.bound_generated, {generated->texture.get(), hud_texture})) {
        g_up.generated_set->setTexture(0, generated->texture.get(), plume::RenderTextureLayout::SHADER_READ,
                                       generated->view.get());
        g_up.generated_set->setTexture(1, hud_texture, plume::RenderTextureLayout::SHADER_READ, hud_view);
      }
      // Los cuadros sin plan (sin escena) dejan un hueco en la cuenta: FSR empieza de nuevo.
      const bool continuous = g_up.fg_last_frame + 1 == p.frame;
      g_up.fg_last_frame = p.frame;
      g_up.fg_frame += continuous ? 1 : 2;
      VkCommandBuffer cb = static_cast<plume::VulkanCommandList&>(list).vk;
#pragma FFX_PRAGMA_WARNING_PUSH
#pragma FFX_PRAGMA_WARNING_DISABLE_DEPRECATIONS
      ffxDispatchDescFrameGenerationPrepare prepare = {};
      prepare.header.type = FFX_API_DISPATCH_DESC_TYPE_FRAMEGENERATION_PREPARE;
      prepare.frameID = g_up.fg_frame;
      prepare.commandList = cb;
      prepare.renderSize = {p.rw, p.rh};
      prepare.jitterOffset = {-p.jx, -p.jy};
      prepare.motionVectorScale = {float(p.rw), float(p.rh)};
      prepare.frameTimeDelta = p.dt;
      prepare.cameraNear = 1.0f;
      prepare.cameraFar = 1.0e6f;
      prepare.cameraFovAngleVertical = p.fov;
      prepare.viewSpaceToMetersFactor = 1.0f;
      prepare.depth = FfxRes(depth->texture.get(), FFX_API_RESOURCE_STATE_COMPUTE_READ, false);
      prepare.motionVectors = FfxRes(mv->texture.get(), FFX_API_RESOURCE_STATE_COMPUTE_READ, false);
#pragma FFX_PRAGMA_WARNING_POP
      ffxDispatchDescFrameGeneration d = {};
      d.header.type = FFX_API_DISPATCH_DESC_TYPE_FRAMEGENERATION;
      d.commandList = cb;
      d.presentColor = FfxRes(upscaled->texture.get(), FFX_API_RESOURCE_STATE_COMPUTE_READ, true);
      d.outputs[0] = FfxRes(generated->texture.get(), FFX_API_RESOURCE_STATE_UNORDERED_ACCESS, true);
      d.numGeneratedFrames = 1;
      d.reset = reset || !continuous;
      d.backbufferTransferFunction = FFX_API_BACKBUFFER_TRANSFER_FUNCTION_SRGB;
      d.minMaxLuminance[1] = 200.0f;
      d.generationRect = {0, 0, int32_t(p.ow), int32_t(p.oh)};
      d.frameID = g_up.fg_frame;
      list.barriers(plume::RenderBarrierStage::COMPUTE,
                    plume::RenderTextureBarrier(generated->texture.get(), plume::RenderTextureLayout::GENERAL));
      ffxReturnCode_t frc = g_fsr.dispatch(&g_fsr.fg, &prepare.header);
      if (frc == FFX_API_RETURN_OK) frc = g_fsr.dispatch(&g_fsr.fg, &d.header);
      list.barriers(plume::RenderBarrierStage::GRAPHICS,
                    plume::RenderTextureBarrier(generated->texture.get(), plume::RenderTextureLayout::SHADER_READ));
      if (frc != FFX_API_RETURN_OK) {
        static bool logged = false;
        if (!logged) {
          logged = true;
          REXLOG_ERROR("AC6 generación de cuadros (Vulkan): ffxDispatch falló ({})", uint32_t(frc));
        }
      } else if (!d.reset) {
        Overlay(list, g_up.generated_set.get(), presented, p, slot, split);
        result.generated = presented;
        ++g_up.fg_generated;
      }
    }
  }
  return result;
}

}  // namespace

void SetTemporalPlan(uint64_t token, TemporalPlan plan) {
  std::lock_guard lock(g_plan_mutex);
  g_plans.emplace_back(token, std::move(plan));
  while (g_plans.size() > 8) g_plans.pop_front();
}

bool FrameGenerationAvailable() {
  return REXCVAR_GET(ac6_vk_upscale) && !g_fsr.fg_failed && !g_fsr.failed && !(g_fsr.loaded.load() && !g_fsr.ok);
}

uint64_t GeneratedFramesPresented() { return g_presented_generated.load(std::memory_order_relaxed); }

bool TemporalAvailable(uint32_t mode) {
  if (!REXCVAR_GET(ac6_vk_upscale)) return false;
  switch (mode) {
    case kFsr3: return !g_fsr.failed && (g_fsr.loaded.load() ? g_fsr.ok : true);
    case kNis: return !g_up.nis_failed && !(g_up.tried && !g_up.ok);
    case kDlss:
    case kXess: return upscalers::Available(mode);
    default: return false;
  }
}

bool Ready() {
  return REXCVAR_GET(ac6_vk_compose) && g.swapchain.load(std::memory_order_relaxed) && !g.stopped &&
         !(g.tried && !g.ok) && PlumeDevice() != nullptr;
}

bool Expected() {
  return REXCVAR_GET(ac6_vk_compose) && REXCVAR_GET(ac6_vk_upscale) && !g.stopped &&
         !g.init_failed.load(std::memory_order_relaxed) && PlumeDevice() != nullptr;
}

void SetSwapchainActive(bool active) { g.swapchain.store(active, std::memory_order_relaxed); }

uint64_t ComposedFrames() { return g.composed.load(std::memory_order_relaxed); }

// E5: cola propia para el swapchain del presentador (en el dispositivo de plume). Vive hasta el cierre del proceso.
std::mutex g_present_queue_mutex;
std::unique_ptr<plume::RenderCommandQueue> g_present_queue;
std::atomic<void (*)()> g_before_device_destroyed{nullptr};

void SetBeforeDeviceDestroyed(void (*fn)()) { g_before_device_destroyed.store(fn); }

bool GetPresentVulkan(PresentVulkan& out) {
  plume::RenderDevice* device = PlumeDevice();
  if (!device) return false;
  std::lock_guard lock(g_present_queue_mutex);
  if (!g_present_queue) g_present_queue = device->createCommandQueue(plume::RenderCommandListType::DIRECT);
  auto* q = static_cast<plume::VulkanCommandQueue*>(g_present_queue.get());
  if (!q || !q->queue) return false;
  auto* dev = static_cast<plume::VulkanDevice*>(device);
  out.instance = uint64_t(dev->renderInterface->instance);
  out.physical = uint64_t(dev->physicalDevice);
  out.device = uint64_t(dev->vk);
  out.queue = uint64_t(q->queue->vk);
  out.family = q->familyIndex;
  out.queue_mutex = q->queue->mutex.get();
  out.get_instance_proc = reinterpret_cast<void*>(vkGetInstanceProcAddr);
  return true;
}

bool Paint(const Frame& frame, uint64_t* out_value, uint64_t* out_semaphore) {
  std::lock_guard lock(g.mutex);
  if (g.stopped || !frame.vk_back_buffer || !Init()) return false;
  Slot& s = g.slots[g.slot];
  g.slot = (g.slot + 1) % kSlots;
  WaitSlot(s);
  CollectDeadUiTextures();
  FreeRetired(false);

  BackBuffer* bb = WrapBackBuffer(VkImage(frame.vk_back_buffer), frame.width, frame.height);
  if (!bb) {
    Fail("no se pudo preparar el búfer del swapchain");
    return false;
  }
  // E3: el bit alto pide el cuadro intermedio (generado) de ese cuadro en vez del real.
  const bool want_generated = (frame.token & kGeneratedFrameBit) != 0;
  const uint64_t token = frame.token & ~kGeneratedFrameBit;
  auto images_lock = present::LockImages();
  present::Source src;
  if (token && !present::FindSource(token, src)) {
    Fail("la imagen del cuadro ya no está en el anillo");
    return false;
  }
  plume::RenderCommandList& list = *s.list;
  list.begin();
  uint64_t movie_tag = 0;  // cuadro de un video del disco, si lo es
  Intermediate* chain = nullptr;  // E5: sin imagen del juego (token 0), negro con la interfaz
  if (token) {
  // La imagen del cuadro se copia a una textura propia y se muestrea esa (muestrear la del anillo leía contenido
  // de cuadros antiguos).
  Intermediate* input = EnsureInput(src.width, src.height, src.ten_bits);
  if (!input) {
    list.end();
    return false;
  }
  list.barriers(plume::RenderBarrierStage::COPY,
                plume::RenderTextureBarrier(input->texture.get(), plume::RenderTextureLayout::COPY_DEST));
  static_cast<plume::VulkanTexture*>(src.texture)->textureLayout = plume::RenderTextureLayout::GENERAL;
  list.copyTextureRegion(plume::RenderTextureCopyLocation::Subresource(input->texture.get()),
                         plume::RenderTextureCopyLocation::Subresource(src.texture));
  list.barriers(plume::RenderBarrierStage::GRAPHICS,
                plume::RenderTextureBarrier(input->texture.get(), plume::RenderTextureLayout::SHADER_READ));
  // E2: reescalado del cuadro (si el CP lo planeó); su salida entra en la cadena de efectos.
  chain = input;
  TemporalPlan plan;
  const bool have_plan = TakePlan(token, plan);
  Intermediate* movie_hd = nullptr;
  if (have_plan) movie_tag = plan.movie_tag;
  if (have_plan && plan.disc_movie && plan.movie_tag && REXCVAR_GET(ac6_movie_hd))
    movie_hd = MovieHdFrame(list, s, plan.movie_tag);
  if (movie_hd) {
    g_up.last_token = token;
    g_up.last_real = movie_hd;
    g_up.last_generated = nullptr;
  } else if (have_plan) {
    if (plan.disc_movie && REXCVAR_GET(ac6_movies_remaster))
      if (Intermediate* clean = RemasterMovie(list, s, *input)) input = clean;
    UpResult up = plan.mode == kNone ? UpResult{input, nullptr} : RunUpscale(list, s, src, plan, input);
    if (plan.movie) {
      if (!up.real) up.real = input;
      up.generated = InterpolateMovie(list, s, *up.real, token, want_generated);
    }
    g_up.last_token = up.real ? token : 0;
    g_up.last_real = up.real;
    g_up.last_generated = up.generated;
    if (!up.real) {
      Fail("no se pudo reescalar el cuadro en Vulkan");
      list.end();
      return false;
    }
  }
  if (token == g_up.last_token && g_up.last_real) {
    // Cuadro ya reescalado (otra pintada del mismo cuadro, o el real después del intermedio).
    chain = want_generated && g_up.last_generated ? g_up.last_generated : g_up.last_real;
  }
  // E5: grabación de video y volcado de cuadros: la imagen del juego (con la gamma, reescalada si toca), sin la
  // interfaz del presentador; una vez por cuadro entregado (el intermedio de la generación también cuenta).
  if (rex::ui::ac6_tap::enabled.load(std::memory_order_relaxed) && frame.token != g.tap_last_token) {
    g.tap_last_token = frame.token;
    const bool float16 = chain->format == plume::RenderFormat::R16G16B16A16_FLOAT;
    if (float16 || chain->format == plume::RenderFormat::R8G8B8A8_UNORM ||
        chain->format == plume::RenderFormat::R10G10B10A2_UNORM) {
      const uint64_t bytes = uint64_t(chain->w) * chain->h * (float16 ? 8 : 4);
      if (s.tap_bytes < bytes) {
        s.tap.reset();
        s.tap = g.device->createBuffer(plume::RenderBufferDesc::ReadbackBuffer(bytes));
        s.tap_bytes = s.tap ? bytes : 0;
      }
      if (s.tap) {
        list.barriers(plume::RenderBarrierStage::COPY,
                      plume::RenderTextureBarrier(chain->texture.get(), plume::RenderTextureLayout::COPY_SOURCE));
        list.copyTextureRegion(
            plume::RenderTextureCopyLocation::PlacedFootprint(s.tap.get(), chain->format, chain->w, chain->h, 1, chain->w),
            plume::RenderTextureCopyLocation::Subresource(chain->texture.get()));
        list.barriers(plume::RenderBarrierStage::GRAPHICS,
                      plume::RenderTextureBarrier(chain->texture.get(), plume::RenderTextureLayout::SHADER_READ));
        s.tap_pending = true;
        s.tap_format = chain->format;
        s.tap_w = chain->w;
        s.tap_h = chain->h;
        s.tap_movie = movie_tag;
        s.tap_time = std::chrono::duration_cast<std::chrono::microseconds>(
                         std::chrono::steady_clock::now().time_since_epoch())
                         .count();
      }
    }
  }
  }  // token
  // Texturas nuevas de la interfaz (antes de abrir el pase).
  std::vector<uint32_t> ui_descriptors(frame.draws.size(), 0);
  for (size_t i = 0; i < frame.draws.size(); ++i)
    if (frame.draws[i].texture) ui_descriptors[i] = UiDescriptor(frame.draws[i].texture, list, s);

  // El búfer trasero compartido no se descarta (UNDEFINED) en cada cuadro: con el dispositivo del swapchain
  // leyéndolo, eso dejaba la imagen en negro. Solo la primera vez.
  if (!bb->initialized) {
    bb->texture->textureLayout = plume::RenderTextureLayout::UNKNOWN;
    list.barriers(plume::RenderBarrierStage::GRAPHICS,
                  plume::RenderTextureBarrier(bb->texture.get(), plume::RenderTextureLayout::GENERAL));
    bb->initialized = true;
  }
  bb->texture->textureLayout = plume::RenderTextureLayout::GENERAL;
  list.barriers(plume::RenderBarrierStage::GRAPHICS,
                plume::RenderTextureBarrier(bb->texture.get(), plume::RenderTextureLayout::COLOR_WRITE));
  bool painted_final = false;
  for (uint32_t i = 0; chain && i < frame.effect_count; ++i) {
    const Effect& e = frame.effects[i];
    const bool final = i + 1 >= frame.effect_count;
    if (e.effect >= kEffectCount || !e.out_w || !e.out_h) break;
    Intermediate* target = nullptr;
    if (!final) {
      target = EnsureIntermediate(i, e.out_w, e.out_h);
      if (!target) break;
      list.barriers(plume::RenderBarrierStage::GRAPHICS,
                    plume::RenderTextureBarrier(target->texture.get(), plume::RenderTextureLayout::COLOR_WRITE));
      list.setFramebuffer(target->fb.get());
      list.setViewports(plume::RenderViewport(0, 0, float(e.out_w), float(e.out_h)));
      list.setScissors(plume::RenderRect(0, 0, int32_t(e.out_w), int32_t(e.out_h)));
    } else {
      list.setFramebuffer(bb->fb.get());
      list.setViewports(plume::RenderViewport(0, 0, float(frame.width), float(frame.height)));
      list.setScissors(plume::RenderRect(0, 0, int32_t(frame.width), int32_t(frame.height)));
    }
    const bool test = final && frame.effect_count == 1 && g.test_pipeline && REXCVAR_GET(ac6_vk_compose_test) &&
                      (e.effect == kBilinear || e.effect == kBilinearDither);
    list.setPipeline(test ? g.test_pipeline.get() : g.effect_pipeline[e.effect][final ? 0 : 1].get());
    list.setGraphicsPipelineLayout(g.effect_layout[e.effect].get());
    list.setGraphicsDescriptorSet(i ? g.intermediate[i - 1].set.get() : chain->set.get(), 0);
    list.setGraphicsPushConstants(0, e.rect, 0, 16);
    if (EffectConstantsSize(e.effect)) list.setGraphicsPushConstants(1, e.constants, 0, EffectConstantsSize(e.effect));
    list.drawInstanced(4, 1, 0, 0);
    if (!final) {
      list.setFramebuffer(nullptr);
      list.barriers(plume::RenderBarrierStage::GRAPHICS,
                    plume::RenderTextureBarrier(target->texture.get(), plume::RenderTextureLayout::SHADER_READ));
    } else {
      painted_final = true;
    }
  }
  if (!painted_final) {
    list.setFramebuffer(bb->fb.get());
    list.setViewports(plume::RenderViewport(0, 0, float(frame.width), float(frame.height)));
    list.clearColor(0, plume::RenderColor(0.0f, 0.0f, 0.0f, 1.0f));
  } else if (frame.clear_count) {
    plume::RenderRect rects[4];
    for (uint32_t i = 0; i < frame.clear_count && i < 4; ++i)
      rects[i] = plume::RenderRect(int32_t(frame.clears[i][0]), int32_t(frame.clears[i][1]),
                                   int32_t(frame.clears[i][0] + frame.clears[i][2]),
                                   int32_t(frame.clears[i][1] + frame.clears[i][3]));
    list.clearColor(0, plume::RenderColor(0.0f, 0.0f, 0.0f, 1.0f), rects, std::min(frame.clear_count, 4u));
  }
  // Interfaz.
  if (!frame.draws.empty() && !frame.vertices.empty()) {
    const uint64_t bytes = uint64_t(frame.vertices.size()) * sizeof(UiVertex);
    if (s.vertex_bytes < bytes) {
      s.vertices.reset();
      s.vertex_bytes = std::max<uint64_t>(bytes * 2, 256 * 1024);
      s.vertices = g.device->createBuffer(plume::RenderBufferDesc::UploadBuffer(s.vertex_bytes, plume::RenderBufferFlag::STORAGE));
      s.vertex_map = s.vertices ? s.vertices->map() : nullptr;
      if (s.vertex_map) {
        const plume::RenderBufferStructuredView view(sizeof(UiVertex));
        s.vertex_set->setBuffer(0, s.vertices.get(), s.vertex_bytes, &view);
      } else {
        s.vertex_bytes = 0;
      }
    }
    if (s.vertex_map) {
      std::memcpy(s.vertex_map, frame.vertices.data(), bytes);
      list.setGraphicsPipelineLayout(g.ui_layout.get());
      list.setGraphicsDescriptorSet(g.ui_textures.get(), 0);
      list.setGraphicsDescriptorSet(g.ui_samplers.get(), 1);
      list.setGraphicsDescriptorSet(s.vertex_set.get(), 2);
      int pipeline = -1;
      for (size_t i = 0; i < frame.draws.size(); ++i) {
        const UiDraw& d = frame.draws[i];
        if (d.texture && !ui_descriptors[i]) continue;
        const int p = d.lines ? 1 : 0;
        if (p != pipeline) {
          list.setPipeline(g.ui_pipeline[p].get());
          list.setGraphicsPipelineLayout(g.ui_layout.get());
          list.setGraphicsDescriptorSet(g.ui_textures.get(), 0);
          list.setGraphicsDescriptorSet(g.ui_samplers.get(), 1);
          list.setGraphicsDescriptorSet(s.vertex_set.get(), 2);
          pipeline = p;
        }
        list.setScissors(plume::RenderRect(int32_t(d.scissor[0]), int32_t(d.scissor[1]),
                                           int32_t(d.scissor[0] + d.scissor[2]), int32_t(d.scissor[1] + d.scissor[3])));
        struct {
          uint32_t first, tex, smp, textured;
          float inv[2];
        } push{d.first, ui_descriptors[i], (d.linear ? 1u : 0u) | (d.repeat ? 2u : 0u), d.texture ? 1u : 0u,
               {d.inv_size[0], d.inv_size[1]}};
        list.setGraphicsPushConstants(0, &push, 0, sizeof(push));
        list.drawInstanced(d.count, 1, 0, 0);
      }
    }
  }
  list.setFramebuffer(nullptr);
  BackBuffer* hdr = frame.vk_hdr_buffer && g.hdr_pipeline && s.hdr_set
                        ? WrapBackBuffer(VkImage(frame.vk_hdr_buffer), frame.width, frame.height, true)
                        : nullptr;
  if (hdr) {
    const plume::RenderTextureBarrier to_read[2] = {
        plume::RenderTextureBarrier(bb->texture.get(), plume::RenderTextureLayout::SHADER_READ),
        plume::RenderTextureBarrier(hdr->texture.get(), plume::RenderTextureLayout::COLOR_WRITE)};
    list.barriers(plume::RenderBarrierStage::GRAPHICS, to_read, 2);
    s.hdr_set->setTexture(0, bb->texture.get(), plume::RenderTextureLayout::SHADER_READ);
    list.setFramebuffer(hdr->fb.get());
    list.setViewports(plume::RenderViewport(0, 0, float(frame.width), float(frame.height)));
    list.setScissors(plume::RenderRect(0, 0, int32_t(frame.width), int32_t(frame.height)));
    list.setPipeline(g.hdr_pipeline.get());
    list.setGraphicsPipelineLayout(g.hdr_layout.get());
    list.setGraphicsDescriptorSet(s.hdr_set.get(), 0);
    const float rect[4] = {-1.0f, -1.0f, 2.0f, 2.0f};
    const double paper = std::clamp(double(REXCVAR_GET(ac6_hdr_paper_white)), 80.0, 500.0);
    const float hdr_push[4] = {float(paper), float(std::clamp(double(REXCVAR_GET(ac6_hdr_peak)), paper, 10000.0)),
                               float(frame.width), float(frame.height)};
    list.setGraphicsPushConstants(0, rect, 0, 16);
    list.setGraphicsPushConstants(1, hdr_push, 0, 16);
    list.drawInstanced(4, 1, 0, 0);
    list.setFramebuffer(nullptr);
    list.barriers(plume::RenderBarrierStage::GRAPHICS,
                  plume::RenderTextureBarrier(hdr->texture.get(), plume::RenderTextureLayout::GENERAL));
  }
  list.barriers(plume::RenderBarrierStage::GRAPHICS,
                plume::RenderTextureBarrier(bb->texture.get(), plume::RenderTextureLayout::GENERAL));
  list.end();
  if (!Submit(s, src)) {
    Fail("vkQueueSubmit falló");
    return false;
  }
  images_lock.unlock();
  *out_value = g.value;
  if (out_semaphore) *out_semaphore = uint64_t(g.semaphore);
  {
    // Diagnóstico cada 2 s: si la presentación se queda esperando, aquí se ve.
    static auto last = std::chrono::steady_clock::now();
    const auto now = std::chrono::steady_clock::now();
    if (REXCVAR_GET(ac6_vk_compose_test) && token && now - last >= std::chrono::seconds(2)) {
      last = now;
      REXLOG_WARN("AC6 VK composición: {} cuadros; señal {}; fuente cuadro {} espera {} (completado {})",
                  g.composed.load() + 1, g.value, frame.token, src.value, present::CompletedValue());
      if (g.input.texture) {
        // Diagnóstico: lee la copia de la imagen y la del anillo, y registra su brillo medio.
        WaitSlot(s);
        auto mean = [&](plume::RenderTexture* t, bool ring, uint32_t w = 0, uint32_t h = 0,
                        plume::RenderFormat fmt = plume::RenderFormat::R8G8B8A8_UNORM) -> double {
          if (!w) w = src.width, h = src.height;
          auto buf = g.device->createBuffer(plume::RenderBufferDesc::ReadbackBuffer(uint64_t(w) * h * 4));
          auto l = g.queue->createCommandList();
          auto f = g.device->createCommandFence();
          l->begin();
          if (ring) {
            static_cast<plume::VulkanTexture*>(t)->textureLayout = plume::RenderTextureLayout::GENERAL;
          } else {
            l->barriers(plume::RenderBarrierStage::COPY,
                        plume::RenderTextureBarrier(t, plume::RenderTextureLayout::COPY_SOURCE));
          }
          l->copyTextureRegion(plume::RenderTextureCopyLocation::PlacedFootprint(buf.get(), fmt, w, h, 1, w),
                               plume::RenderTextureCopyLocation::Subresource(t));
          if (!ring)
            l->barriers(plume::RenderBarrierStage::GRAPHICS,
                        plume::RenderTextureBarrier(t, plume::RenderTextureLayout::SHADER_READ));
          l->end();
          const plume::RenderCommandList* lists[] = {l.get()};
          g.queue->executeCommandLists(lists, 1, nullptr, 0, nullptr, 0, f.get());
          g.queue->waitForCommandFence(f.get());
          const auto* p = static_cast<const uint8_t*>(buf->map());
          double sum = 0;
          for (size_t i = 0; i < size_t(w) * h; i += 97) sum += p[i * 4] + p[i * 4 + 1] + p[i * 4 + 2];
          buf->unmap();
          return sum / 3.0 / double((size_t(w) * h + 96) / 97);
        };
        auto lock2 = present::LockImages();
        present::Source now_src;
        const bool still = present::FindSource(frame.token, now_src) && now_src.texture == src.texture;
        const double back = mean(bb->texture.get(), true, frame.width, frame.height, kBackFormat);
        REXLOG_WARN("AC6 VK composición (diagnóstico): copia {:.1f}, anillo {:.1f} (sigue {}), búfer trasero {:.1f}, "
                    "{}x{} {}, gen {}; efecto {} rect ({:.3f},{:.3f},{:.3f},{:.3f}) salida {}x{} en ({},{})",
                    mean(g.input.texture.get(), false), still ? mean(src.texture, true) : -1.0, still, back, src.width,
                    src.height, src.ten_bits ? "10 bits" : "8 bits", src.generation, frame.effects[0].effect,
                    frame.effects[0].rect[0], frame.effects[0].rect[1], frame.effects[0].rect[2], frame.effects[0].rect[3],
                    frame.effects[0].out_w, frame.effects[0].out_h, frame.effects[0].x, frame.effects[0].y);
      }
    }
  }
  if (want_generated && chain && chain == g_up.last_generated && chain != &g_movie.midpoint)
    g_presented_generated.fetch_add(1, std::memory_order_relaxed);
  if (g_movie.offered && REXCVAR_GET(ac6_cutscene_log)) {
    const auto now = std::chrono::steady_clock::now();
    if (g_movie.last_log == std::chrono::steady_clock::time_point{}) g_movie.last_log = now;
    if (now - g_movie.last_log >= std::chrono::seconds(5)) {
      REXLOG_WARN("Cinemática a 60 FPS: {} cuadros originales y {} intermedios enviados a Vulkan",
                  g_movie.offered, g_movie.generated);
      g_movie.offered = g_movie.generated = 0;
      g_movie.last_log = now;
    }
  }
  if (g_up.fg_generated) {
    // Generación de cuadros: cuántos intermedios se generaron y cuántos llegaron a pantalla (cada 10 s).
    static auto last = std::chrono::steady_clock::now();
    static uint64_t last_generated = 0, last_presented = 0, last_composed = 0;
    const auto now = std::chrono::steady_clock::now();
    if (now - last >= std::chrono::seconds(10)) {
      const uint64_t presented = g_presented_generated.load(std::memory_order_relaxed);
      const uint64_t composed = g.composed.load(std::memory_order_relaxed);
      REXLOG_WARN("AC6 generación de cuadros (Vulkan): {} intermedios generados y {} presentados de {} cuadros en {:.0f} s",
                  g_up.fg_generated - last_generated, presented - last_presented, composed - last_composed,
                  std::chrono::duration<double>(now - last).count());
      last = now;
      last_generated = g_up.fg_generated;
      last_presented = presented;
      last_composed = composed;
    }
  }
  if (g.composed.fetch_add(1, std::memory_order_relaxed) == 0)
    REXLOG_WARN("AC6 VK composición: primer cuadro compuesto en Vulkan ({}x{}, {} efectos, {} draws de interfaz)",
                frame.width, frame.height, frame.effect_count, frame.draws.size());
  return true;
}

void ReleaseBackBuffers() {
  std::lock_guard lock(g.mutex);
  if (!g.ok) return;
  WaitAll();
  for (BackBuffer& b : g.back_buffers) RetireBackBuffer(b);
  g.back_buffers.clear();
  FreeRetired(true);
}

// Capturas que esperan a la GPU sin el cerrojo: el cierre las espera antes de destruir la cola.
std::atomic<int> g_captures_in_flight{0};

bool Capture(uint64_t token, uint32_t& width, uint32_t& height, std::vector<uint8_t>& rgbx) {
  std::unique_lock lock(g.mutex);
  if (!g.ok || g.stopped) return false;
  g_captures_in_flight.fetch_add(1, std::memory_order_acq_rel);
  struct InFlight {
    ~InFlight() { g_captures_in_flight.fetch_sub(1, std::memory_order_acq_rel); }
  } in_flight;  // declarado antes que el búfer y la valla: se suelta después de destruirlos
  plume::RenderCommandQueue* const queue = g.queue.get();
  auto images_lock = present::LockImages();
  present::Source src;
  token &= ~kGeneratedFrameBit;
  if (!present::FindSource(token, src)) return false;
  // E2: si ese cuadro ya se reescaló, se captura el resultado (tamaño de salida, con interfaz y gamma).
  Intermediate* upscaled = token == g_up.last_token ? g_up.last_real : nullptr;
  const uint32_t w = upscaled ? upscaled->w : src.width, h = upscaled ? upscaled->h : src.height;
  using F = plume::RenderFormat;
  const F f = upscaled ? upscaled->format : (src.ten_bits ? F::R10G10B10A2_UNORM : F::R8G8B8A8_UNORM);
  const uint32_t bpp = f == F::R16G16B16A16_FLOAT ? 8 : 4;
  auto buffer = g.device->createBuffer(plume::RenderBufferDesc::ReadbackBuffer(uint64_t(w) * h * bpp));
  auto list = g.queue->createCommandList();
  auto fence = g.device->createCommandFence();
  if (!buffer || !list || !fence) return false;
  list->begin();
  if (upscaled) {
    list->barriers(plume::RenderBarrierStage::COPY,
                   plume::RenderTextureBarrier(upscaled->texture.get(), plume::RenderTextureLayout::COPY_SOURCE));
    list->copyTextureRegion(plume::RenderTextureCopyLocation::PlacedFootprint(buffer.get(), f, w, h, 1, w),
                            plume::RenderTextureCopyLocation::Subresource(upscaled->texture.get()));
    list->barriers(plume::RenderBarrierStage::GRAPHICS,
                   plume::RenderTextureBarrier(upscaled->texture.get(), plume::RenderTextureLayout::SHADER_READ));
  } else {
    // La imagen está en GENERAL (present::Copy); la copia no cambia su layout.
    static_cast<plume::VulkanTexture*>(src.texture)->textureLayout = plume::RenderTextureLayout::GENERAL;
    list->copyTextureRegion(plume::RenderTextureCopyLocation::PlacedFootprint(buffer.get(), f, w, h, 1, w),
                            plume::RenderTextureCopyLocation::Subresource(src.texture));
  }
  list->end();
  auto* q = static_cast<plume::VulkanCommandQueue*>(g.queue.get());
  auto* vl = static_cast<plume::VulkanCommandList*>(list.get());
  const uint64_t wait = src.value;
  VkSemaphore wait_semaphore = VkSemaphore(src.semaphore);
  VkTimelineSemaphoreSubmitInfo timeline{VK_STRUCTURE_TYPE_TIMELINE_SEMAPHORE_SUBMIT_INFO};
  timeline.waitSemaphoreValueCount = 1;
  timeline.pWaitSemaphoreValues = &wait;
  const VkPipelineStageFlags stage = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
  VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
  submit.pNext = &timeline;
  submit.waitSemaphoreCount = 1;
  submit.pWaitSemaphores = &wait_semaphore;
  submit.pWaitDstStageMask = &stage;
  submit.commandBufferCount = 1;
  submit.pCommandBuffers = &vl->vk;
  VkResult res;
  {
    std::lock_guard qlock(*q->queue->mutex);
    res = vkQueueSubmit(q->queue->vk, 1, &submit, static_cast<plume::VulkanCommandFence*>(fence.get())->vk);
  }
  images_lock.unlock();
  // Sin esperar a la GPU con el cerrojo de la composición: cada captura frenaba la presentación ~100 ms.
  lock.unlock();
  if (res != VK_SUCCESS) return false;
  queue->waitForCommandFence(fence.get());
  const auto* data = static_cast<const uint8_t*>(buffer->map());
  if (!data) return false;
  width = w;
  height = h;
  if (f == F::R16G16B16A16_FLOAT) {
    Float16ToRgbx(data, size_t(w) * h, rgbx);
    buffer->unmap();
    return true;
  }
  rgbx.resize(size_t(width) * height * 4);
  for (size_t i = 0; i < size_t(width) * height; ++i) {
    uint32_t p;
    std::memcpy(&p, data + i * 4, 4);
    if (f == F::R10G10B10A2_UNORM) {
      // R10G10B10A2 -> 8 bits, como Packed10bpcRGBTo8bpcBytes.
      auto c = [](uint32_t v) { return uint8_t((v * 255 + 511) / 1023); };
      rgbx[i * 4 + 0] = c(p & 1023);
      rgbx[i * 4 + 1] = c((p >> 10) & 1023);
      rgbx[i * 4 + 2] = c((p >> 20) & 1023);
    } else {
      rgbx[i * 4 + 0] = uint8_t(p);
      rgbx[i * 4 + 1] = uint8_t(p >> 8);
      rgbx[i * 4 + 2] = uint8_t(p >> 16);
    }
    rgbx[i * 4 + 3] = 255;
  }
  buffer->unmap();
  return true;
}

uint64_t CreateUiTexture(uint32_t width, uint32_t height, const uint8_t* rgba) {
  if (!width || !height || !rgba) return 0;
  std::lock_guard lock(g_ui_mutex);
  const uint64_t id = g_ui_next++;
  UiTexture& t = g_ui[id];
  t.w = width;
  t.h = height;
  t.data.assign(rgba, rgba + size_t(width) * height * 4);
  return id;
}

void DestroyUiTexture(uint64_t id) {
  std::lock_guard lock(g_ui_mutex);
  auto it = g_ui.find(id);
  if (it == g_ui.end()) return;
  if (it->second.texture && !g.stopped) g_ui_dead.push_back(std::move(it->second));
  g_ui.erase(it);
}

void Shutdown() {
  // Marcas del cierre (si se queda colgado, la última dice dónde).
  REXLOG_WARN("AC6 cierre: composición Vulkan");
  if (auto fn = g_before_device_destroyed.exchange(nullptr)) fn();  // E5: el swapchain del presentador
  REXLOG_WARN("AC6 cierre: swapchain del presentador soltado");
  {
    // E5: el swapchain del presentador puede seguir vivo; su cola no se destruye después que el dispositivo.
    std::lock_guard lock(g_present_queue_mutex);
    (void)g_present_queue.release();
  }
  std::lock_guard lock(g.mutex);
  if (g.stopped) return;
  g.stopped = true;
  // Una captura puede estar esperando a la GPU sin el cerrojo (Capture): no destruir la cola ni el dispositivo bajo ella.
  for (int i = 0; i < 2000 && g_captures_in_flight.load(std::memory_order_acquire) > 0; ++i)
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  if (!g.device || !g.tried) return;
  if (g.queue) WaitAll();
  REXLOG_WARN("AC6 cierre: composición sin trabajo pendiente");
  auto* dev = static_cast<plume::VulkanDevice*>(g.device);
  for (BackBuffer& b : g.back_buffers) RetireBackBuffer(b);
  g.back_buffers.clear();
  {
    std::lock_guard ui(g_ui_mutex);
    for (auto& [id, t] : g_ui) {
      t.view.reset();
      t.texture.reset();
      t.descriptor = 0;
    }
    g_ui_dead.clear();
  }
  FreeRetired(true);

  DestroyFsrContext();
  REXLOG_WARN("AC6 cierre: contextos de FidelityFX destruidos");
  upscalers::Shutdown();
  REXLOG_WARN("AC6 cierre: DLSS/XeSS cerrados");
  g_up = Up{};
  g_movie = MovieInterpolation{};
  g_remaster_movie = MovieRemaster{};
  g_movie_hd = Intermediate{};
  for (Intermediate& m : g.intermediate) m = Intermediate{};
  g.input = Intermediate{};
  for (Slot& s : g.slots) s = Slot{};
  for (auto& p : g.ui_pipeline) p.reset();
  for (auto& s : g.ui_sampler) s.reset();
  g.white_view.reset();
  g.white.reset();
  g.ui_textures.reset();
  g.ui_samplers.reset();
  g.ui_layout.reset();
  g.ui_vs.reset();
  g.ui_ps.reset();
  for (uint32_t e = 0; e < kEffectCount; ++e) {
    g.effect_pipeline[e][0].reset();
    g.effect_pipeline[e][1].reset();
    g.effect_layout[e].reset();
    g.effect_ps[e].reset();
  }
  g.test_pipeline.reset();
  g.test_ps.reset();
  g.hdr_pipeline.reset();
  g.hdr_layout.reset();
  g.hdr_ps.reset();
  g.rect_vs.reset();
  g.linear_clamp.reset();
  g.queue.reset();
  if (g.semaphore) vkDestroySemaphore(dev->vk, g.semaphore, nullptr);
  g.semaphore = VK_NULL_HANDLE;
  g.ok = false;
}

}  // namespace ac6::vk::compose
