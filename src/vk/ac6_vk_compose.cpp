// AC6 Vulkan, E1: composición de la imagen final en plume (ver native/ui/ac6_vk_compose.h). Pinta en el búfer
// trasero compartido de Ac6VkSwapchain la imagen del juego (ya con gamma, E1.1), los efectos espaciales del
// presentador (bilineal, CAS, FSR 1, con los SPIR-V del SDK), el recuadro y la interfaz grabada (ImGui), y señala
// una barrera D3D12 compartida. Hilo del presentador. Código propio.

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <d3d12.h>
#include <wrl/client.h>

#include <native/ui/ac6_vk_compose.h>

#include "ac6_vk_present.h"
#include "ac6_vk_shaders.h"

#include <plume_vulkan.h>

#include <rex/cvar.h>
#include <rex/logging.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <bit>
#include <cstring>
#include <mutex>
#include <unordered_map>
#include <vector>

REXCVAR_DEFINE_BOOL(ac6_vk_compose, true, "AC6/Vulkan",
                    "E1: compone la imagen final (bilineal, CAS, FSR 1, barras e interfaz) en el renderer Vulkan "
                    "y la presenta sin trabajo de GPU en D3D12. Sin efecto con FSR 3.1, DLSS, XeSS o NIS");

REXCVAR_DEFINE_BOOL(ac6_vk_compose_test, false, "AC6/Testing",
                    "E1 (diagnóstico): el último pase lee la imagen con un shader propio (Load, sin muestreador)");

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

using Microsoft::WRL::ComPtr;
constexpr uint32_t kSlots = 3, kUiTextures = 1024;
constexpr plume::RenderFormat kBackFormat = plume::RenderFormat::B8G8R8A8_UNORM;
constexpr plume::RenderFormat kIntermediateFormat = plume::RenderFormat::R10G10B10A2_UNORM;  // como D3D12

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
  ID3D12Resource* key = nullptr;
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
  std::vector<std::unique_ptr<plume::RenderBuffer>> staging;
};

struct State {
  std::mutex mutex;
  bool tried = false, ok = false, stopped = false;
  std::atomic<bool> swapchain{false};
  plume::RenderDevice* device = nullptr;
  std::unique_ptr<plume::RenderCommandQueue> queue;
  ComPtr<ID3D12Device> d3d;
  ComPtr<ID3D12Fence> fence;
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

void WaitSlot(Slot& s) {
  if (!s.submit) return;
  g.queue->waitForCommandFence(s.fence.get());
  g.completed = std::max(g.completed, s.submit);
  s.submit = 0;
  s.staging.clear();
}

void WaitAll() {
  for (Slot& s : g.slots) WaitSlot(s);
  FreeRetired(true);
}

bool CreateSharedFence(plume::VulkanDevice* dev) {
  if (FAILED(g.d3d->CreateFence(0, D3D12_FENCE_FLAG_SHARED, IID_PPV_ARGS(&g.fence)))) return false;
  HANDLE handle = nullptr;
  if (FAILED(g.d3d->CreateSharedHandle(g.fence.Get(), nullptr, GENERIC_ALL, nullptr, &handle))) return false;
  VkSemaphoreCreateInfo info{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
  bool ok = vkCreateSemaphore(dev->vk, &info, nullptr, &g.semaphore) == VK_SUCCESS;
  auto import = PFN_vkImportSemaphoreWin32HandleKHR(vkGetDeviceProcAddr(dev->vk, "vkImportSemaphoreWin32HandleKHR"));
  if (ok && import) {
    VkImportSemaphoreWin32HandleInfoKHR i{VK_STRUCTURE_TYPE_IMPORT_SEMAPHORE_WIN32_HANDLE_INFO_KHR};
    i.semaphore = g.semaphore;
    i.handleType = VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_D3D12_FENCE_BIT;
    i.handle = handle;
    ok = import(dev->vk, &i) == VK_SUCCESS;
  } else {
    ok = false;
  }
  CloseHandle(handle);
  return ok;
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

bool Init(ID3D12Resource* back_buffer) {
  if (g.tried) return g.ok;
  g.device = PlumeDevice();
  if (!g.device) return false;  // aún no: se reintenta
  g.tried = true;
  auto* dev = static_cast<plume::VulkanDevice*>(g.device);
  g.queue = g.device->createCommandQueue(plume::RenderCommandListType::DIRECT);
  if (!g.queue || FAILED(back_buffer->GetDevice(IID_PPV_ARGS(&g.d3d))) || !CreateSharedFence(dev)) {
    Fail("no se pudo crear la cola o la barrera compartida");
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
    b.dstBlendAlpha = plume::RenderBlend::ONE;  // como el ImmediateDrawer de D3D12
    d.renderTargetBlend[0] = b;
    g.ui_pipeline[i] = g.device->createGraphicsPipeline(d);
    if (!g.ui_pipeline[i]) return false;
  }
  g.ok = true;
  REXLOG_WARN("AC6 VK composición: lista (efectos, recuadro e interfaz en Vulkan)");
  return true;
}

// Importa en plume un búfer trasero D3D12 compartido (B8G8R8A8).
BackBuffer* ImportBackBuffer(ID3D12Resource* resource, uint32_t w, uint32_t h) {
  for (BackBuffer& b : g.back_buffers)
    if (b.key == resource && b.w == w && b.h == h) return &b;
  auto* dev = static_cast<plume::VulkanDevice*>(g.device);
  HANDLE handle = nullptr;
  if (FAILED(g.d3d->CreateSharedHandle(resource, nullptr, GENERIC_ALL, nullptr, &handle))) return nullptr;
  BackBuffer b;
  b.key = resource;
  b.w = w;
  b.h = h;
  VkExternalMemoryImageCreateInfo external{VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO};
  external.handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_D3D12_RESOURCE_BIT;
  VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
  info.pNext = &external;
  info.imageType = VK_IMAGE_TYPE_2D;
  info.format = VK_FORMAT_B8G8R8A8_UNORM;
  info.extent = {w, h, 1};
  info.mipLevels = 1;
  info.arrayLayers = 1;
  info.samples = VK_SAMPLE_COUNT_1_BIT;
  info.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
  bool ok = vkCreateImage(dev->vk, &info, nullptr, &b.image) == VK_SUCCESS;
  auto properties =
      PFN_vkGetMemoryWin32HandlePropertiesKHR(vkGetDeviceProcAddr(dev->vk, "vkGetMemoryWin32HandlePropertiesKHR"));
  VkMemoryWin32HandlePropertiesKHR props{VK_STRUCTURE_TYPE_MEMORY_WIN32_HANDLE_PROPERTIES_KHR};
  ok = ok && properties &&
       properties(dev->vk, VK_EXTERNAL_MEMORY_HANDLE_TYPE_D3D12_RESOURCE_BIT, handle, &props) == VK_SUCCESS;
  if (ok) {
    VkMemoryRequirements req;
    vkGetImageMemoryRequirements(dev->vk, b.image, &req);
    const uint32_t both = props.memoryTypeBits & req.memoryTypeBits;
    const uint32_t bits = both ? both : props.memoryTypeBits;
    VkImportMemoryWin32HandleInfoKHR import{VK_STRUCTURE_TYPE_IMPORT_MEMORY_WIN32_HANDLE_INFO_KHR};
    import.handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_D3D12_RESOURCE_BIT;
    import.handle = handle;
    VkMemoryDedicatedAllocateInfo dedicated{VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO};
    dedicated.pNext = &import;
    dedicated.image = b.image;
    VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    alloc.pNext = &dedicated;
    alloc.allocationSize = req.size;
    alloc.memoryTypeIndex = uint32_t(std::countr_zero(bits));
    ok = bits && vkAllocateMemory(dev->vk, &alloc, nullptr, &b.memory) == VK_SUCCESS &&
         vkBindImageMemory(dev->vk, b.image, b.memory, 0) == VK_SUCCESS;
  }
  CloseHandle(handle);
  if (ok) {
    b.texture = std::make_unique<plume::VulkanTexture>(dev, b.image);
    b.texture->desc = plume::RenderTextureDesc::ColorTarget(w, h, kBackFormat);
    b.texture->imageFormat = VK_FORMAT_B8G8R8A8_UNORM;
    b.texture->fillSubresourceRange(); b.texture->createImageView(VK_FORMAT_B8G8R8A8_UNORM);  // plume no la crea para imágenes ajenas
    const plume::RenderTexture* t = b.texture.get();
    b.fb = g.device->createFramebuffer(plume::RenderFramebufferDesc(&t, 1));
    ok = b.fb != nullptr;
  }
  if (!ok) {
    b.fb.reset();
    b.texture.reset();
    if (b.image) vkDestroyImage(dev->vk, b.image, nullptr);
    if (b.memory) vkFreeMemory(dev->vk, b.memory, nullptr);
    return nullptr;
  }
  g.back_buffers.push_back(std::move(b));
  return &g.back_buffers.back();
}

void RetireBackBuffer(BackBuffer& b) {
  Retired r;
  r.fb = std::move(b.fb);
  r.texture = std::move(b.texture);  // no es dueña de la imagen; suelta su vista
  r.image = b.image;
  r.memory = b.memory;
  r.after = g.submits;
  g.retired.push_back(std::move(r));
}

Intermediate* EnsureTarget(Intermediate& m, uint32_t w, uint32_t h, plume::RenderFormat format);

Intermediate* EnsureIntermediate(uint32_t i, uint32_t w, uint32_t h) {
  return EnsureTarget(g.intermediate[i], w, h, kIntermediateFormat);
}

// Copia propia de la imagen del cuadro.
Intermediate* EnsureInput(uint32_t w, uint32_t h, bool ten_bits) {
  return EnsureTarget(g.input, w, h, ten_bits ? plume::RenderFormat::R10G10B10A2_UNORM : plume::RenderFormat::R8G8B8A8_UNORM);
}

Intermediate* EnsureTarget(Intermediate& m, uint32_t w, uint32_t h, plume::RenderFormat format) {
  if (m.texture && m.w == w && m.h == h && m.format == format) return &m;
  if (m.texture) {
    Retired r;
    r.fb = std::move(m.fb);
    r.set = std::move(m.set);
    r.view = std::move(m.view);
    r.texture = std::move(m.texture);
    r.after = g.submits;
    g.retired.push_back(std::move(r));
  }
  m.texture = g.device->createTexture(plume::RenderTextureDesc::ColorTarget(w, h, format));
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
    r.after = g.submits;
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
  VkD3D12FenceSubmitInfoKHR values{VK_STRUCTURE_TYPE_D3D12_FENCE_SUBMIT_INFO_KHR};
  values.waitSemaphoreValuesCount = 1;
  values.pWaitSemaphoreValues = &wait;
  values.signalSemaphoreValuesCount = 1;
  values.pSignalSemaphoreValues = &signal;
  const VkPipelineStageFlags stage = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
  VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
  submit.pNext = &values;
  submit.waitSemaphoreCount = 1;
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

}  // namespace

bool Ready() {
  return REXCVAR_GET(ac6_vk_compose) && g.swapchain.load(std::memory_order_relaxed) && !g.stopped &&
         !(g.tried && !g.ok) && PlumeDevice() != nullptr;
}

void SetSwapchainActive(bool active) { g.swapchain.store(active, std::memory_order_relaxed); }

uint64_t ComposedFrames() { return g.composed.load(std::memory_order_relaxed); }

bool Paint(const Frame& frame, ID3D12Fence** out_fence, uint64_t* out_value) {
  std::lock_guard lock(g.mutex);
  if (g.stopped || !frame.back_buffer || !Init(frame.back_buffer)) return false;
  Slot& s = g.slots[g.slot];
  g.slot = (g.slot + 1) % kSlots;
  WaitSlot(s);
  CollectDeadUiTextures();
  FreeRetired(false);

  BackBuffer* bb = ImportBackBuffer(frame.back_buffer, frame.width, frame.height);
  if (!bb) {
    Fail("no se pudo importar el búfer trasero");
    return false;
  }
  auto images_lock = present::LockImages();
  present::Source src;
  if (!present::FindSource(frame.token, src)) {
    Fail("la imagen del cuadro ya no está en el anillo");
    return false;
  }
  plume::RenderCommandList& list = *s.list;
  list.begin();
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
  // Texturas nuevas de la interfaz (antes de abrir el pase).
  std::vector<uint32_t> ui_descriptors(frame.draws.size(), 0);
  for (size_t i = 0; i < frame.draws.size(); ++i)
    if (frame.draws[i].texture) ui_descriptors[i] = UiDescriptor(frame.draws[i].texture, list, s);

  // El búfer trasero compartido no se descarta (UNDEFINED) en cada cuadro: con el dispositivo del swapchain
  // leyéndolo, eso dejaba la imagen en negro hasta que D3D12 la usaba una vez. Solo la primera vez.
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
  for (uint32_t i = 0; i < frame.effect_count; ++i) {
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
    list.setGraphicsDescriptorSet(i ? g.intermediate[i - 1].set.get() : input->set.get(), 0);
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
  list.barriers(plume::RenderBarrierStage::GRAPHICS,
                plume::RenderTextureBarrier(bb->texture.get(), plume::RenderTextureLayout::GENERAL));
  list.end();
  if (!Submit(s, src)) {
    Fail("vkQueueSubmit falló");
    return false;
  }
  images_lock.unlock();
  *out_fence = g.fence.Get();
  *out_value = g.value;
  {
    // Diagnóstico cada 2 s: si la cola D3D12 se queda esperando, aquí se ve.
    static auto last = std::chrono::steady_clock::now();
    const auto now = std::chrono::steady_clock::now();
    if (REXCVAR_GET(ac6_vk_compose_test) && now - last >= std::chrono::seconds(2)) {
      last = now;
      REXLOG_WARN("AC6 VK composición: {} cuadros; señal {} (D3D12 ve {}); fuente cuadro {} espera {} (completado {})",
                  g.composed.load() + 1, g.value, g.fence->GetCompletedValue(), frame.token, src.value,
                  present::CompletedValue());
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

bool Capture(uint64_t token, uint32_t& width, uint32_t& height, std::vector<uint8_t>& rgbx) {
  std::lock_guard lock(g.mutex);
  if (!g.ok || g.stopped) return false;
  auto images_lock = present::LockImages();
  present::Source src;
  if (!present::FindSource(token, src)) return false;
  const uint32_t bpp = 4;
  auto buffer = g.device->createBuffer(plume::RenderBufferDesc::ReadbackBuffer(uint64_t(src.width) * src.height * bpp));
  auto list = g.queue->createCommandList();
  auto fence = g.device->createCommandFence();
  if (!buffer || !list || !fence) return false;
  list->begin();
  const plume::RenderFormat f = src.ten_bits ? plume::RenderFormat::R10G10B10A2_UNORM : plume::RenderFormat::R8G8B8A8_UNORM;
  // La imagen está en GENERAL (present::Copy); la copia no cambia su layout.
  static_cast<plume::VulkanTexture*>(src.texture)->textureLayout = plume::RenderTextureLayout::GENERAL;
  list->copyTextureRegion(plume::RenderTextureCopyLocation::PlacedFootprint(buffer.get(), f, src.width, src.height, 1, src.width),
                          plume::RenderTextureCopyLocation::Subresource(src.texture));
  list->end();
  auto* q = static_cast<plume::VulkanCommandQueue*>(g.queue.get());
  auto* vl = static_cast<plume::VulkanCommandList*>(list.get());
  const uint64_t wait = src.value;
  VkSemaphore wait_semaphore = VkSemaphore(src.semaphore);
  VkD3D12FenceSubmitInfoKHR values{VK_STRUCTURE_TYPE_D3D12_FENCE_SUBMIT_INFO_KHR};
  values.waitSemaphoreValuesCount = 1;
  values.pWaitSemaphoreValues = &wait;
  const VkPipelineStageFlags stage = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
  VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
  submit.pNext = &values;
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
  if (res != VK_SUCCESS) return false;
  g.queue->waitForCommandFence(fence.get());
  const auto* data = static_cast<const uint8_t*>(buffer->map());
  if (!data) return false;
  width = src.width;
  height = src.height;
  rgbx.resize(size_t(width) * height * 4);
  for (size_t i = 0; i < size_t(width) * height; ++i) {
    uint32_t p;
    std::memcpy(&p, data + i * 4, 4);
    if (src.ten_bits) {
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
  std::lock_guard lock(g.mutex);
  if (g.stopped) return;
  g.stopped = true;
  if (!g.device || !g.tried) return;
  if (g.queue) WaitAll();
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
  g.rect_vs.reset();
  g.linear_clamp.reset();
  g.queue.reset();
  if (g.semaphore) vkDestroySemaphore(dev->vk, g.semaphore, nullptr);
  g.semaphore = VK_NULL_HANDLE;
  g.fence.Reset();
  g.d3d.Reset();
  g.ok = false;
}

}  // namespace ac6::vk::compose
