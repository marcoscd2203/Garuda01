#pragma once
// AC6Recomp, E5.4: presentador sin D3D12. La ventana se entrega con Ac6VkSwapchain en el dispositivo Vulkan del
// juego (plume); la composición (ac6_vk_compose) pinta en sus búferes la imagen del cuadro, los efectos y la interfaz.
// El buzón de imágenes del SDK solo lleva el número de cuadro (ac6_vk_token): no hay texturas que escribir. Antes del
// primer cuadro del renderer se pinta negro con la interfaz. Código propio.

#include <cstdint>
#include <memory>

#include <native/ui/graphics_provider.h>
#include <rex/ui/presenter.h>
#include <rex/ui/surface.h>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace rex::ui::d3d12 {

class Ac6VkSwapchain;

class Ac6VkPresenter final : public Presenter {
 public:
  static std::unique_ptr<Ac6VkPresenter> Create(HostGpuLossCallback host_gpu_loss_callback);
  ~Ac6VkPresenter() override;

  Surface::TypeFlags GetSupportedSurfaceTypes() const override;
  bool CaptureGuestOutput(RawImage& image_out) override;

 protected:
  SurfacePaintConnectResult ConnectOrReconnectPaintingToSurfaceFromUIThread(
      Surface& new_surface, uint32_t new_surface_width, uint32_t new_surface_height, bool was_paintable,
      bool& is_vsync_implicit_out) override;
  void DisconnectPaintingFromSurfaceFromUIThreadImpl() override;
  bool RefreshGuestOutputImpl(uint32_t mailbox_index, uint32_t frontbuffer_width, uint32_t frontbuffer_height,
                              std::function<bool(GuestOutputRefreshContext& context)> refresher,
                              bool& is_8bpc_out) override;
  PaintResult PaintAndPresentImpl(bool execute_ui_drawers) override;

 private:
  explicit Ac6VkPresenter(HostGpuLossCallback host_gpu_loss_callback);
  // El swapchain necesita el dispositivo de plume, que se crea después que la ventana: se crea al pintar.
  bool EnsureSwapchain();
  void DestroySwapchain();

  HWND hwnd_ = nullptr;
  uint32_t width_ = 0, height_ = 0;
  std::unique_ptr<Ac6VkSwapchain> swapchain_;
  bool swapchain_failed_ = false;
};

// Proveedor del sistema gráfico sin D3D12 (Ac6VkGraphicsSystem). CreateImmediateDrawer devuelve nullptr: la
// aplicación lo envuelve con ac6::vk::compose::WrapImmediateDrawer, que sin dibujador interior solo graba para plume.
class Ac6VkProvider final : public GraphicsProvider {
 public:
  static std::unique_ptr<Ac6VkProvider> Create() { return std::unique_ptr<Ac6VkProvider>(new Ac6VkProvider()); }
  std::unique_ptr<Presenter> CreatePresenter(
      Presenter::HostGpuLossCallback host_gpu_loss_callback = Presenter::FatalErrorHostGpuLossCallback) override;
  std::unique_ptr<ImmediateDrawer> CreateImmediateDrawer() override { return nullptr; }

 private:
  Ac6VkProvider() = default;
};

}  // namespace rex::ui::d3d12
