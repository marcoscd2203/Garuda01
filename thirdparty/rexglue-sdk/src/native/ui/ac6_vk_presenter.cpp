// AC6Recomp, E5.4: ver native/ui/ac6_vk_presenter.h. Código propio; el cálculo del flujo de efectos y sus
// constantes es el del SDK (Presenter).

#include <native/ui/ac6_vk_presenter.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <string>

#include <native/ui/ac6_vk_compose.h>
#include <native/ui/ac6_record_ui_draw_context.h>
#include <native/ui/ac6_vk_swapchain.h>
#include <rex/cvar.h>
#include <rex/graphics/stall_stats.h>
#include <rex/logging.h>
#include <rex/ui/ac6_frame_tap.h>
#include <rex/ui/present_stats.h>
#include <rex/ui/surface_win.h>

// Opciones de la presentación (los nombres d3d12_* se conservan: son los de la configuración del jugador, el
// launcher y el menú F4).
REXCVAR_DEFINE_BOOL(d3d12_allow_variable_refresh_rate_and_tearing, true, "UI/D3D12",
                    "Permite el refresco variable y el tearing al presentar");
REXCVAR_DEFINE_STRING(present_sync, "mailbox", "UI/D3D12",
                      "Sincronización vertical: inmediato (sin esperar; tearing si el "
                      "monitor no tiene G-Sync/FreeSync), mailbox (sin tearing, muestra el "
                      "último cuadro en cada refresco), fifo (VSync clásico, espera al "
                      "refresco) o adaptativo (VSync mientras llega a tiempo; tearing solo "
                      "en los cuadros que llegan tarde)")
    .allowed({"inmediato", "mailbox", "fifo", "adaptativo"});
REXCVAR_DEFINE_INT32(d3d12_max_frame_latency, 1, "UI/D3D12", "Cuadros en cola de la presentación (1-3)")
    .range(1, 3);

namespace rex::ui {
REXCVAR_DECLARE(bool, ac6_reflex_log);

namespace {
// Lado máximo de textura (el flujo de efectos del SDK lo usa de límite).
constexpr uint32_t kMaxDimension = 16384;
}  // namespace

std::unique_ptr<Presenter> Ac6VkProvider::CreatePresenter(Presenter::HostGpuLossCallback host_gpu_loss_callback) {
  return Ac6VkPresenter::Create(host_gpu_loss_callback);
}

std::unique_ptr<Ac6VkPresenter> Ac6VkPresenter::Create(HostGpuLossCallback host_gpu_loss_callback) {
  auto presenter = std::unique_ptr<Ac6VkPresenter>(new Ac6VkPresenter(host_gpu_loss_callback));
  if (!presenter->InitializeCommonSurfaceIndependent()) return nullptr;
  REXLOG_ERROR("AC6 presentación: presentador Vulkan");
  return presenter;
}

Ac6VkPresenter::Ac6VkPresenter(HostGpuLossCallback host_gpu_loss_callback) : Presenter(host_gpu_loss_callback) {}

Ac6VkPresenter::~Ac6VkPresenter() {
  ac6_tap::Shutdown();
  DestroySwapchain();
}

Surface::TypeFlags Ac6VkPresenter::GetSupportedSurfaceTypes() const {
  return Surface::kTypeFlag_Win32Hwnd;
}

bool Ac6VkPresenter::CaptureGuestOutput(RawImage& image_out) {
  uint64_t token = 0;
  {
    uint32_t mailbox_index;
    GuestOutputProperties properties;
    std::unique_lock<std::mutex> lock(ConsumeGuestOutput(mailbox_index, &properties, nullptr));
    if (mailbox_index != UINT32_MAX) token = properties.ac6_vk_token;
  }
  if (!token) return false;
  image_out.data.clear();
  if (!ac6::vk::compose::Capture(token, image_out.width, image_out.height, image_out.data)) return false;
  image_out.stride = size_t(image_out.width) * 4;
  return true;
}

void Ac6VkPresenter::DestroySwapchain() {
  if (!swapchain_) return;
  ac6::vk::compose::ReleaseBackBuffers();
  swapchain_.reset();
}

Presenter::SurfacePaintConnectResult Ac6VkPresenter::ConnectOrReconnectPaintingToSurfaceFromUIThread(
    Surface& new_surface, uint32_t new_surface_width, uint32_t new_surface_height, bool was_paintable,
    bool& is_vsync_implicit_out) {
  is_vsync_implicit_out = false;
  if (new_surface.GetType() != Surface::kTypeIndex_Win32Hwnd) return SurfacePaintConnectResult::kFailureSurfaceUnusable;
  const HWND hwnd = static_cast<const Win32HwndSurface&>(new_surface).hwnd();
  const uint32_t width = std::min(new_surface_width, kMaxDimension);
  const uint32_t height = std::min(new_surface_height, kMaxDimension);
  if (swapchain_ && hwnd != hwnd_) DestroySwapchain();
  if (was_paintable && swapchain_ && width == width_ && height == height_)
    return SurfacePaintConnectResult::kSuccessUnchanged;
  hwnd_ = hwnd;
  width_ = width;
  height_ = height;
  if (swapchain_) {
    ac6::vk::compose::ReleaseBackBuffers();
    if (!swapchain_->Resize(width_, height_)) {
      REXLOG_ERROR("AC6 presentación: no se pudo cambiar el tamaño del swapchain ({}x{})", width_, height_);
      swapchain_.reset();
    }
  }
  // Si aún no hay swapchain (el dispositivo de plume llega después), se crea al pintar.
  return SurfacePaintConnectResult::kSuccess;
}

void Ac6VkPresenter::DisconnectPaintingFromSurfaceFromUIThreadImpl() {
  DestroySwapchain();
  hwnd_ = nullptr;
}

bool Ac6VkPresenter::EnsureSwapchain() {
  if (swapchain_) return true;
  if (!hwnd_ || swapchain_failed_ || !width_ || !height_) return false;
  ac6::vk::compose::PresentVulkan pv;
  if (!ac6::vk::compose::GetPresentVulkan(pv)) return false;  // el dispositivo de plume aún no existe
  swapchain_ = Ac6VkSwapchain::Create(hwnd_);
  if (swapchain_ && !swapchain_->Resize(width_, height_)) swapchain_.reset();
  if (!swapchain_) {
    swapchain_failed_ = true;
    REXLOG_ERROR("AC6 presentación: no se pudo crear el swapchain Vulkan; no se mostrará imagen");
    return false;
  }
  return true;
}

bool Ac6VkPresenter::RefreshGuestOutputImpl(uint32_t mailbox_index, uint32_t frontbuffer_width,
                                            uint32_t frontbuffer_height,
                                            std::function<bool(GuestOutputRefreshContext& context)> refresher,
                                            bool& is_8bpc_out) {
  (void)mailbox_index;
  (void)frontbuffer_width;
  (void)frontbuffer_height;
  // La imagen la tiene el renderer (ac6_vk_present); el CP solo pone el número de cuadro en el buzón.
  class Context final : public GuestOutputRefreshContext {
   public:
    explicit Context(bool& is_8bpc) : GuestOutputRefreshContext(is_8bpc) {}
  };
  Context context(is_8bpc_out);
  return refresher(context);
}

Presenter::PaintResult Ac6VkPresenter::PaintAndPresentImpl(bool execute_ui_drawers) {
  if (!EnsureSwapchain()) return PaintResult::kNotPresented;
  namespace cv = ac6::vk::compose;

  const auto wait_begin = std::chrono::steady_clock::now();
  const uint32_t index =
      swapchain_->BeginFrame(uint32_t(std::clamp(REXCVAR_GET(d3d12_max_frame_latency), 1, 3)));
  SetLastPresentWaitMs(
      std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - wait_begin).count());

  GuestOutputProperties properties;
  GuestOutputPaintConfig paint_config;
  bool have_output = false;
  {
    uint32_t mailbox_index;
    std::unique_lock<std::mutex> lock(ConsumeGuestOutput(mailbox_index, &properties, &paint_config));
    have_output = mailbox_index != UINT32_MAX;
  }

  cv::SetSwapchainActive(true);
  cv::Frame frame;
  frame.vk_back_buffer = swapchain_->vk_buffer(index);
  frame.vk_hdr_buffer = swapchain_->vk_hdr_buffer(index);
  frame.width = width_;
  frame.height = height_;
  frame.token = have_output ? properties.ac6_vk_token : 0;

  if (REXCVAR_GET(ac6_reflex_log) && frame.token) {
    // AC6Recomp (pruebas): imágenes distintas que llegan a la pantalla y su reparto.
    using Clock = std::chrono::steady_clock;
    static uint64_t s_last = 0;
    static Clock::time_point s_time{}, s_start{};
    static double s_sum = 0, s_sum2 = 0, s_worst = 0;
    static uint32_t s_count = 0;
    if (frame.token != s_last) {
      const auto now = Clock::now();
      const double ms = std::chrono::duration<double, std::milli>(now - s_time).count();
      s_last = frame.token;
      s_time = now;
      if (ms < 500.0) s_sum += ms, s_sum2 += ms * ms, s_worst = std::max(s_worst, ms), ++s_count;
      const double window = std::chrono::duration<double>(now - s_start).count();
      if (window > 5.0) {
        if (s_count) {
          const double mean = s_sum / s_count;
          REXLOG_WARN("AC6 pantalla: {:.1f} imágenes distintas/s, {:.2f} ms de media, desviación {:.2f}, peor {:.1f}",
                      s_count / window, mean, std::sqrt(std::max(0.0, s_sum2 / s_count - mean * mean)), s_worst);
        }
        s_sum = s_sum2 = s_worst = 0, s_count = 0, s_start = now;
      }
    }
  }

  if (frame.token) {
    const GuestOutputPaintFlow flow = GetGuestOutputPaintFlow(properties, frame.width, frame.height, kMaxDimension,
                                                              kMaxDimension, paint_config);
    frame.effect_count = uint32_t(std::min<size_t>(flow.effect_count, cv::kMaxEffects));
    for (uint32_t i = 0; i < frame.effect_count; ++i) {
      cv::Effect& e = frame.effects[i];
      const bool is_final = i + 1 >= frame.effect_count;
      union {
        BilinearConstants bilinear;
#if defined(REX_HAS_FIDELITYFX_SDK)
        CasSharpenConstants cas_sharpen;
        CasResampleConstants cas_resample;
        FsrEasuConstants fsr_easu;
        FsrRcasConstants fsr_rcas;
#endif
      } c;
      e.constants_size = 0;
      switch (flow.effects[i]) {
        case GuestOutputPaintEffect::kBilinear:
        case GuestOutputPaintEffect::kBilinearDither:
          e.effect = flow.effects[i] == GuestOutputPaintEffect::kBilinear ? cv::kBilinear : cv::kBilinearDither;
          c.bilinear.Initialize(flow, i);
          e.constants_size = sizeof(c.bilinear);
          break;
#if defined(REX_HAS_FIDELITYFX_SDK)
        case GuestOutputPaintEffect::kCasSharpen:
        case GuestOutputPaintEffect::kCasSharpenDither:
          e.effect = flow.effects[i] == GuestOutputPaintEffect::kCasSharpen ? cv::kCasSharpen : cv::kCasSharpenDither;
          c.cas_sharpen.Initialize(flow, i, paint_config);
          e.constants_size = sizeof(c.cas_sharpen);
          break;
        case GuestOutputPaintEffect::kCasResample:
        case GuestOutputPaintEffect::kCasResampleDither:
          e.effect =
              flow.effects[i] == GuestOutputPaintEffect::kCasResample ? cv::kCasResample : cv::kCasResampleDither;
          c.cas_resample.Initialize(flow, i, paint_config);
          e.constants_size = sizeof(c.cas_resample);
          break;
        case GuestOutputPaintEffect::kFsrEasu:
          e.effect = cv::kFsrEasu;
          c.fsr_easu.Initialize(flow, i);
          e.constants_size = sizeof(c.fsr_easu);
          break;
        case GuestOutputPaintEffect::kFsrRcas:
        case GuestOutputPaintEffect::kFsrRcasDither:
          e.effect = flow.effects[i] == GuestOutputPaintEffect::kFsrRcas ? cv::kFsrRcas : cv::kFsrRcasDither;
          c.fsr_rcas.Initialize(flow, i, paint_config);
          e.constants_size = sizeof(c.fsr_rcas);
          break;
#endif
        default:
          e.effect = cv::kBilinear;
          c.bilinear.Initialize(flow, i);
          e.constants_size = sizeof(c.bilinear);
          break;
      }
      e.out_w = flow.effect_output_sizes[i].first;
      e.out_h = flow.effect_output_sizes[i].second;
      flow.GetEffectOutputOffset(i, e.x, e.y);
      // Convención Vulkan: +Y hacia abajo, viewport del destino.
      const float vw = is_final ? float(frame.width) : float(e.out_w);
      const float vh = is_final ? float(frame.height) : float(e.out_h);
      e.rect[0] = -1.0f + float(e.x) * 2.0f / vw;
      e.rect[1] = -1.0f + float(e.y) * 2.0f / vh;
      e.rect[2] = float(e.out_w) * 2.0f / vw;
      e.rect[3] = float(e.out_h) * 2.0f / vh;
      std::memcpy(e.constants, &c, std::min<size_t>(e.constants_size, sizeof(e.constants)));
    }
    if (frame.effect_count) {
      frame.clear_count = uint32_t(std::min<size_t>(flow.letterbox_clear_rectangle_count, 4));
      for (uint32_t i = 0; i < frame.clear_count; ++i) {
        const GuestOutputPaintFlow::ClearRectangle& r = flow.letterbox_clear_rectangles[i];
        frame.clears[i][0] = r.x;
        frame.clears[i][1] = r.y;
        frame.clears[i][2] = r.width;
        frame.clears[i][3] = r.height;
      }
    }
  }
  if (execute_ui_drawers) {
    Ac6RecordUIDrawContext ui_draw_context(*this, frame.width, frame.height, frame);
    ExecuteUIDrawersFromUIThread(ui_draw_context);
  }

  uint64_t value = 0, semaphore = 0;
  const bool painted = cv::Ready() && cv::Paint(frame, &value, &semaphore) && semaphore;
  // Sin cuadro pintado (composición aún no lista o fallo): se presenta el búfer como estaba (negro al principio).
  bool lost = false;
  const bool presented =
      swapchain_->Present(REXCVAR_GET(present_sync), REXCVAR_GET(d3d12_allow_variable_refresh_rate_and_tearing),
                          lost, painted ? semaphore : 0, painted ? value : 0);
  {
    // Ritmo real de presentación para el registro de rendimiento.
    namespace ss = rex::graphics::stall_stats;
    static std::chrono::steady_clock::time_point s_last_present{};
    const auto present_now = std::chrono::steady_clock::now();
    if (s_last_present.time_since_epoch().count() != 0) {
      const uint32_t gap_us = uint32_t(std::min<int64_t>(
          std::chrono::duration_cast<std::chrono::microseconds>(present_now - s_last_present).count(), INT32_MAX));
      uint32_t prev = ss::host_present_max_gap_us.load(std::memory_order_relaxed);
      while (gap_us > prev &&
             !ss::host_present_max_gap_us.compare_exchange_weak(prev, gap_us, std::memory_order_relaxed)) {
      }
      if (gap_us > 25000) ss::host_present_slow.fetch_add(1, std::memory_order_relaxed);
    }
    s_last_present = present_now;
    ss::host_presents.fetch_add(1, std::memory_order_relaxed);
  }
  if (lost) return PaintResult::kGpuLostResponsible;
  return presented ? PaintResult::kPresented : PaintResult::kNotPresented;
}

}  // namespace rex::ui
