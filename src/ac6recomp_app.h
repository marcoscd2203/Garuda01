#pragma once

#include <memory>
#include <string>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/rex_app.h>
#if defined(_WIN32)
#include <rex/graphics/ac6_vk_graphics.h>
#include <windows.h>
#endif
#if REX_HAS_VULKAN
#include <rex/graphics/vulkan/graphics_system.h>
#endif

#include "ac6_backend_fixes/ac6_widescreen.h"
#include "ac6_media.h"
#include "ac6_movie_hd.h"
#include "ac6_session_log.h"
#include "ac6_native_graphics.h"
#include "ac6_native_graphics_overlay.h"
#include "ac6_menu.h"
#include "ac6_first_run.h"
#include <rex/filesystem.h>
#include "render_hooks.h"
#include "ac6_autotest.h"
#include "vk/ac6_vk.h"
#include <rex/graphics/graphics_system.h>
#include "generated/ac6recomp_config.h"

REXCVAR_DECLARE(std::string, ac6_graphics_backend);

// Defined in main.cpp: the config preset suite (session defaults + fix
// payload expansion) and its post-logging summary lines.
void ApplyAc6ConfigPresets();
void LogAc6ConfigPresetSummary();

REXCVAR_DECLARE(std::string, ac6_vk_renderer);
namespace rex::ui {
extern std::string ac6_engine_label;
extern bool ac6_engine_fallback;
}

class Ac6recompApp : public rex::ReXApp {
 public:
  using rex::ReXApp::ReXApp;

  Ac6recompApp(rex::ui::WindowedAppContext& ctx, std::string_view name, rex::PPCImageInfo ppc_info)
      : rex::ReXApp(ctx, name, ppc_info) {
    REXLOG_INFO("Ac6recompApp constructor");
  }

  static std::unique_ptr<rex::ui::WindowedApp> Create(
      rex::ui::WindowedAppContext& ctx) {
    REXLOG_INFO("Ac6recompApp::Create");
    return std::unique_ptr<Ac6recompApp>(new Ac6recompApp(ctx, "ac6recomp", PPCImageConfig));
  }

 protected:
  // Ace Combat 6 title id: selects the right .iso when several are present
  // and rejects wrong/corrupt images with a clear message.
  uint32_t OnGetExpectedTitleId() const override { return 0x4E4D07D1; }

  // Runs right after the toml is parsed and before anything consumes cvars:
  // the one place presets can both see the user's real values and still act
  // before logging/window/graphics read the results.
  void OnConfigLoaded() override { ApplyAc6ConfigPresets(); }

  void OnPreSetup(rex::RuntimeConfig& config) override {
    REXLOG_INFO("Ac6recompApp::OnPreSetup");
    rex::ReXApp::OnPreSetup(config);
    LogAc6ConfigPresetSummary();

    std::string requested_backend = REXCVAR_GET(ac6_graphics_backend);
#if defined(_WIN32)
    // Único motor: el renderer Vulkan propio (procesador de órdenes y presentador Vulkan). Sin Vulkan 1.2 se avisa
    // y se sale.
    if (REXCVAR_GET(ac6_vk_renderer) != "todo") {
      REXLOG_ERROR("AC6 motor: ac6_vk_renderer = {} ya no existe; se usa todo",
                   REXCVAR_GET(ac6_vk_renderer));
      REXCVAR_SET(ac6_vk_renderer, std::string("todo"));
    }
    if (!::ac6::vk::VulkanUsable()) {
      REXLOG_ERROR("AC6 motor: no hay una tarjeta con Vulkan 1.2: no se puede jugar");
      MessageBoxW(nullptr,
                  L"Esta tarjeta gráfica (o su controlador) no admite Vulkan 1.2, que hace falta para jugar. "
                  L"Actualiza el controlador de la tarjeta gráfica.\n\n"
                  L"This graphics card (or its driver) does not support Vulkan 1.2, which is required to play. "
                  L"Update the graphics driver.",
                  L"Ace Combat 6", MB_OK | MB_ICONERROR);
      ExitProcess(3);
    }
    config.graphics = REX_GRAPHICS_BACKEND(rex::graphics::Ac6VkGraphicsSystem);
    REXLOG_ERROR("AC6 motor: Vulkan");
    return;
#endif
#if REX_HAS_VULKAN
    if (requested_backend == "vulkan" || requested_backend == "auto") {
      config.graphics =
          REX_GRAPHICS_BACKEND(rex::graphics::vulkan::VulkanGraphicsSystem);
      REXLOG_INFO("Ac6recompApp: selected Vulkan graphics backend");
      return;
    }
#endif
    REXLOG_WARN("Ac6recompApp: requested graphics backend '{}' is not available in this build",
                requested_backend);
  }

  void OnPostSetup() override {
    REXLOG_INFO("Ac6recompApp::OnPostSetup");
    rex::ReXApp::OnPostSetup();

    auto* graphics_sys = runtime()->graphics_system();
    if (graphics_sys) {
        graphics_sys->SetFrameBoundaryCallback([](rex::memory::Memory* memory) {
            ::ac6::graphics::OnFrameBoundary(memory);
            ::ac6::vk::OnFrameEnd();
        });
        // AC6 Vulkan: renderer propio (ac6_vk_renderer; documentos/PLAN-VULKAN.md).
        ::ac6::vk::Initialize(dynamic_cast<rex::graphics::GraphicsSystem*>(graphics_sys),
                             runtime()->memory());
        {
            const bool vulkan = ::ac6::vk::Replaces();
            rex::ui::ac6_engine_fallback = !vulkan;
            if (!vulkan) REXLOG_ERROR("AC6 motor: el renderer Vulkan no pudo iniciarse: sin imagen");
            rex::ui::ac6_engine_label = vulkan ? "Motor: Vulkan" : "Motor: Vulkan (no pudo iniciarse)";
            // Nivel error: es el único que se escribe en modo rendimiento.
            REXLOG_ERROR("AC6 motor gráfico activo: {}", rex::ui::ac6_engine_label);
        }
        REXLOG_INFO("Ac6recompApp: Native frame boundary callback registered");
        // AC6Recomp: capturas periódicas para las pruebas (ac6_screenshot_dir).
        ::ac6::autotest::StartScreenshotThread(graphics_sys->presenter());
        ::ac6::media::Initialize(graphics_sys->presenter());
        // Videos del disco remasterizados: codificación del compilador (termina aquí) o volcado de cuadros.
        ::ac6::movie_hd::Start();
        ::ac6::session::Start();
    }
  }

  void OnSetupFonts(ImFontAtlas* atlas) override { ::ac6::menu::SetupFonts(atlas); }

  void OnCreateDialogs(rex::ui::ImGuiDrawer* drawer) override {
    REXLOG_INFO("Ac6recompApp::OnCreateDialogs");
    native_graphics_status_dialog_ =
        std::make_unique<ac6::graphics::NativeGraphicsStatusDialog>(drawer);
    native_graphics_status_dialog_->Show();

    // AC6Recomp: menú de ajustes dentro del juego (F4 / LS + RS).
    settings_menu_ = std::make_unique<ac6::menu::SettingsMenu>(
        drawer, rex::filesystem::GetExecutableFolder() / "ac6recomp.toml");
    // Pantalla de preparación del primer inicio: la última, encima de todo.
    prep_dialog_ = std::make_unique<ac6::first_run::PrepDialog>(drawer);

    // Feed the F3 debug overlay the game's own frame stats so its guest
    // frametime graph and counter reflect the real sim cadence (SDK cannot
    // reach into the AC6 app layer, so it takes them through this callback).
    // Must be here, not OnPostSetup: the debug overlay is created just before
    // OnCreateDialogs, but OnPostSetup runs BEFORE the overlay exists, so a
    // provider set there is silently dropped.
    SetGuestFrameStats([]() -> rex::ui::FrameStats {
        const ::ac6::FrameStats s = ::ac6::GetFrameStats();
        return rex::ui::FrameStats{s.frame_time_ms, s.fps, s.frame_count};
    });
  }

  // ReXApp::OnDestroy destruye el ImGuiDrawer justo después de OnShutdown. El diálogo se
  // desengancha del drawer al destruirse, así que debe irse antes: si esperaba al destructor
  // de la app, usaba un drawer ya liberado (crash al cerrar en ImGui::IsAnyMouseDown).
  void OnCloseRequested() override {
    ::ac6::autotest::ShutdownStep("cierre pedido: terminando el título");
    ::ac6::vk::CloseGuestGate();
  }

  void OnLaunchModule(std::function<void()> launch) override {
    if (!prep_dialog_) {
      launch();
      return;
    }
    prep_dialog_->Start(std::move(launch), [this](std::function<void()> fn) {
      app_context().CallInUIThread(std::move(fn));
    });
  }

  void OnShutdown() override {
    if (prep_dialog_) prep_dialog_->Stop();
    ::ac6::autotest::ShutdownStep("video y capturas");
    ::ac6::media::Shutdown();
    ::ac6::movie_hd::Shutdown();
    ::ac6::autotest::ShutdownStep("sesión");
    ::ac6::session::Finish("normal");
    ::ac6::WidescreenShutdown();
    ::ac6::autotest::ShutdownStep("renderer Vulkan");
    ::ac6::vk::Shutdown();
    ::ac6::autotest::ShutdownStep("hilo de capturas");
    ::ac6::autotest::StopScreenshotThread();
    prep_dialog_.reset();
    settings_menu_.reset();
    native_graphics_status_dialog_.reset();
    ::ac6::autotest::ShutdownStep("hilo del juego");
  }

 private:
  std::unique_ptr<ac6::graphics::NativeGraphicsStatusDialog> native_graphics_status_dialog_;
  std::unique_ptr<ac6::menu::SettingsMenu> settings_menu_;
  std::unique_ptr<ac6::first_run::PrepDialog> prep_dialog_;
};

