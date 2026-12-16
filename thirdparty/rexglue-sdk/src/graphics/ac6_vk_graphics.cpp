// AC6Recomp, E5.3: ver rex/graphics/ac6_vk_graphics.h. Código propio.

#include <rex/graphics/ac6_vk_graphics.h>

#include <algorithm>
#include <chrono>
#include <memory>
#include <thread>
#include <unordered_map>

#include <native/ui/ac6_vk_compose.h>
#include <native/ui/ac6_vk_presenter.h>
#include <rex/cvar.h>
#include <rex/graphics/ac6_reflex.h>
#include <rex/graphics/command_processor.h>
#include <rex/graphics/ac6_upscale.h>
#include <rex/graphics/pipeline/shader/shader.h>
#include <rex/graphics/registers.h>
#include <rex/graphics/rt_trace.h>
#include <rex/hash.h>
#include <rex/kernel/xboxkrnl/video.h>
#include <rex/logging.h>
#include <rex/thread.h>
#include <rex/ui/presenter.h>

#include "../../../../../src/ac6_backend_fixes/ac6_backend_hooks.h"
#include "../../../../../src/ac6_native_state.h"
#include "../../../../../src/vk/ac6_vk.h"
#include "../../../../../src/vk/ac6_vk_present.h"

REXCVAR_DECLARE(bool, ac6_fsr3_log);
REXCVAR_DECLARE(bool, ac6_frame_generation_only);
REXCVAR_DECLARE(bool, ac6_movies_60);

namespace rex::graphics {
namespace {

class Ac6VkCommandProcessor final : public CommandProcessor {
 public:
  Ac6VkCommandProcessor(GraphicsSystem* graphics_system, system::KernelState* kernel_state)
      : CommandProcessor(graphics_system, kernel_state) {}

  void TracePlaybackWroteMemory(uint32_t, uint32_t) override {}
  void RestoreEdramSnapshot(const void*) override {}

  void IssueSwap(uint32_t frontbuffer_ptr, uint32_t frontbuffer_width, uint32_t frontbuffer_height) override;

 protected:
  bool SetupContext() override {
    ac6::vk::present::SetNative();
    REXLOG_ERROR("AC6 CP: procesador de órdenes Vulkan");
    return true;
  }
  void ShutdownContext() override { shaders_.clear(); }

  // Con ac6_light_cp (por defecto) los IM_LOAD ni llegan; si no, el shader solo se guarda (no se traduce).
  Shader* LoadShader(xenos::ShaderType shader_type, uint32_t, const uint32_t* host_address,
                     uint32_t dword_count) override {
    const uint64_t hash = XXH3_64bits(host_address, dword_count * sizeof(uint32_t));
    auto& slot = shaders_[hash];
    if (!slot) slot = std::make_unique<Shader>(shader_type, hash, host_address, dword_count);
    return slot.get();
  }

  // Dibuja el renderer propio; aquí solo se le avisa.
  bool IssueDraw(xenos::PrimitiveType primitive_type, uint32_t index_count, IndexBufferInfo* index_buffer_info,
                 bool) override {
    const RegisterFile& regs = *register_file_;
    if (regs.Get<reg::RB_MODECONTROL>().edram_mode == xenos::EdramMode::kCopy) {
      ac6::native::OnCpCopy(regs.values);
      return true;
    }
    ac6::native::OnCpDraw(
        uint32_t(primitive_type), index_count, index_buffer_info ? index_buffer_info->guest_base : 0,
        index_buffer_info && index_buffer_info->format == xenos::IndexFormat::kInt32 ? 4 : 2, regs.values,
        bin_select_);
    return true;
  }
  bool IssueCopy() override { return true; }

 private:
  std::unordered_map<uint64_t, std::unique_ptr<Shader>> shaders_;
};

void Ac6VkCommandProcessor::IssueSwap(uint32_t frontbuffer_ptr, uint32_t frontbuffer_width,
                                      uint32_t frontbuffer_height) {
  rt_trace::FrameBoundary();
  ui::Presenter* presenter = graphics_system_->presenter();
  if (!presenter) return;
  {
    // La llamada de fin de cuadro de AC6 (en el hilo del CP, antes de elegir la imagen).
    system::GraphicsSwapSubmission submission = {};
    submission.frontbuffer_virtual_address = frontbuffer_ptr;
    submission.frontbuffer_width = frontbuffer_width;
    submission.frontbuffer_height = frontbuffer_height;
    graphics_system_->HandleVideoSwap(submission);
  }

  namespace cv = ac6::vk::compose;
  namespace present = ac6::vk::present;
  bool ten_bits = false, gamma_done = false;
  uint64_t token = 0;
  present::FsrShared fsr_frame;
  if (ac6::vk::Presenting())
    present::SetGammaRamp(reinterpret_cast<const uint32_t*>(gamma_ramp_256_entry_table()),
                          reinterpret_cast<const uint32_t*>(gamma_ramp_pwl_rgb()));
  const bool own =
      ac6::vk::Presenting() && present::AcquireNative(ten_bits, fsr_frame, &gamma_done, &token) && token;
  if (own && !gamma_done) {
    // Nadie más aplica la rampa del juego: la imagen se presenta tal cual.
    static bool logged = false;
    if (!logged) {
      logged = true;
      REXLOG_ERROR("AC6 CP: la imagen del renderer llega sin la gamma del juego; se presenta así");
    }
  }
  if (own && fsr_frame.valid)
    ac6fsr::SetExternalFrame(fsr_frame.depth, fsr_frame.jitter_x,
                             fsr_frame.jitter_y, fsr_frame.draws, fsr_frame.objects, fsr_frame.cameras);

  // Tamaño del cuadro: el de la imagen del renderer; sin ella, el del intercambio.
  uint32_t guest_width = frontbuffer_width, guest_height = frontbuffer_height;
  if (own) {
    present::Source src;
    auto lock = present::LockImages();
    if (present::FindSource(token, src)) {
      guest_width = src.width;
      guest_height = src.height;
    }
  }
  if (!guest_width || !guest_height) {
    guest_width = std::max(guest_width, 1u);
    guest_height = std::max(guest_height, 1u);
  }

  {
    system::GraphicsSwapSubmission last = {};
    uint64_t sequence = 0;
    graphics_system_->GetLastSwapSubmission(&last, &sequence);
    if (!sequence) {
      last.frontbuffer_virtual_address = frontbuffer_ptr;
      last.frontbuffer_width = frontbuffer_width;
      last.frontbuffer_height = frontbuffer_height;
    }
    ac6::backend::ReportSwapDecision(last, sequence, ac6::backend::SwapSourceType::kGuestSwapTexture, false,
                                     guest_width, guest_height, guest_width, guest_height, 0, 0);
  }

  system::X_VIDEO_MODE video_mode;
  kernel::xboxkrnl::VdQueryVideoMode(&video_mode);
  const uint32_t display_width = std::max(uint32_t(1), uint32_t(video_mode.display_width));
  const uint32_t display_height = std::max(uint32_t(1), uint32_t(video_mode.display_height));

  // E2: reescalado (FSR 3.1, DLSS, XeSS o NIS) en la composición; si no sabe hacerlo, el cuadro va sin reescalar.
  uint32_t fsr_width = 0, fsr_height = 0;
  bool fsr = ac6fsr::PlanOutput(guest_width, guest_height, fsr_width, fsr_height);
  bool e2 = false, e2_generate = false;
  using Clock = std::chrono::steady_clock;
  const auto now = Clock::now();
  static Clock::time_point last_movie{};
  static uint64_t last_movie_token = 0;
  static unsigned movie_intervals = 0;
  static double movie_interval = 1000.0 / 30.0;
  const bool movie = own && fsr_frame.disc_movie && REXCVAR_GET(ac6_movies_60) && cv::Ready();
  const double movie_gap = std::chrono::duration<double, std::milli>(now - last_movie).count();
  const bool movie_pair = movie && last_movie_token && token == last_movie_token + 1 &&
                          movie_gap >= 25.0 && movie_gap <= 50.0;
  if (movie_pair) {
    if (!movie_intervals) movie_interval = movie_gap;
    else movie_interval += (movie_gap - movie_interval) * 0.12;
    movie_intervals = std::min(movie_intervals + 1, 3u);
  } else {
    movie_intervals = 0;
  }
  last_movie = now;
  last_movie_token = movie ? token : 0;
  const bool movie_generate = movie_intervals >= 2;
  cv::TemporalPlan plan;
  {
    // The disc movie and its subtitles form a complete 2D frame. Spatial scaling avoids temporal trails.
    const uint32_t configured_mode = ac6fsr::VulkanMode();
    const bool spatial_movie = fsr_frame.disc_movie && configured_mode != cv::kNone;
    const uint32_t mode = spatial_movie ? cv::kNis : configured_mode;
    if (spatial_movie && (uint64_t(fsr_width) > 2ull * guest_width || uint64_t(fsr_height) > 2ull * guest_height)) {
      fsr_width = 2 * guest_width;
      fsr_height = 2 * guest_height;
    }
    const bool can = fsr && own && mode != cv::kNone && cv::Ready() && cv::TemporalAvailable(mode) &&
                     (mode != cv::kNis || gamma_done) &&
                     (!spatial_movie || fsr_width > guest_width || fsr_height > guest_height);
    {
      static uint32_t last_reason = ~0u;
      const uint32_t reason = !fsr ? 1 : !own ? 2 : mode == cv::kNone ? 4 : !cv::Ready() ? 5
                              : !cv::TemporalAvailable(mode) ? 6 : !can ? 9 : 0;
      if (reason != last_reason && REXCVAR_GET(ac6_fsr3_log)) {
        last_reason = reason;
        REXLOG_WARN("AC6 reescalado Vulkan: {} (motivo {})", reason ? "sin reescalar" : "en Vulkan",
                    reason);
      }
    }
    if (can) {
      e2 = ac6fsr::PlanVulkan(guest_width, guest_height, fsr_width, fsr_height, fsr_frame.depth,
                              fsr_frame.ids, ten_bits, spatial_movie, plan);
      e2_generate = e2 && plan.generate && !plan.reset;
    }
    if (!e2) fsr = false;
  }
  if (e2 || movie || (own && fsr_frame.disc_movie && cv::Ready())) {
    plan.movie = movie;
    plan.disc_movie = fsr_frame.disc_movie;
    plan.movie_tag = fsr_frame.movie_tag;
    cv::SetTemporalPlan(token, std::move(plan));
  }

  // Generación de cuadros: primero el intermedio y, medio intervalo después, el real.
  bool second = false;
  auto refresh = [&]() -> bool {
    return presenter->RefreshGuestOutput(
        fsr ? fsr_width : guest_width, fsr ? fsr_height : guest_height, display_width, display_height,
        [&](ui::Presenter::GuestOutputRefreshContext& context) -> bool {
          if (!own) return false;  // sin imagen del renderer: se queda la anterior
          context.SetIs8bpc(!ten_bits);
          const bool generated = (movie_generate || e2_generate) && !second;
          if (generated) ac6reflex::present_id.fetch_sub(ac6reflex::kIdsPerFrame / 2);
          ui::Presenter::Ac6SetRefreshVulkanToken(generated ? token | cv::kGeneratedFrameBit : token);
          return true;
        });
  };
  const uint64_t frame_number = ac6reflex::swap_frame.fetch_add(1);
  ac6reflex::present_id.store(ac6reflex::RealId(frame_number));
  const bool refreshed = refresh();
  const bool two_frames = movie_generate || e2_generate;
  ac6reflex::frame_generation.store(two_frames, std::memory_order_relaxed);
  if (refreshed && two_frames) {
    static Clock::time_point s_last{};
    static double s_interval = 16.67;
    const auto now = Clock::now();
    if (!movie_generate) {
      const double gap = std::chrono::duration<double, std::milli>(now - s_last).count();
      if (s_last.time_since_epoch().count() && gap < 60.0) s_interval += (gap - s_interval) * 0.1;
      s_last = now;
    }
    GraphicsSystem::NotifyGuestPresent();  // el juego no espera por el reparto
    const double interval = movie_generate ? std::clamp(movie_interval, 28.0, 38.0) : s_interval;
    const auto due = now + std::chrono::duration_cast<Clock::duration>(
                               std::chrono::duration<double, std::milli>(std::clamp(interval * 0.5, 2.0, 25.0)));
    for (auto t = now; t < due; t = Clock::now()) {
      const auto left = std::chrono::duration_cast<std::chrono::microseconds>(due - t);
      if (left > std::chrono::microseconds(600))
        rex::thread::HighResolutionSleep(left - std::chrono::microseconds(300));
      else
        std::this_thread::yield();
    }
    second = true;
    if (movie_generate || !REXCVAR_GET(ac6_frame_generation_only)) {
      ac6reflex::present_id.store(ac6reflex::RealId(frame_number));
      refresh();
    }
  }
  ac6fsr::EndFrame();
  if (refreshed && !two_frames) GraphicsSystem::NotifyGuestPresent();
}

}  // namespace

Ac6VkGraphicsSystem::Ac6VkGraphicsSystem() = default;
Ac6VkGraphicsSystem::~Ac6VkGraphicsSystem() = default;

void Ac6VkGraphicsSystem::CreateProvider(bool) { provider_ = ui::Ac6VkProvider::Create(); }

std::unique_ptr<CommandProcessor> Ac6VkGraphicsSystem::CreateCommandProcessor() {
  return std::make_unique<Ac6VkCommandProcessor>(this, kernel_state_);
}

}  // namespace rex::graphics
