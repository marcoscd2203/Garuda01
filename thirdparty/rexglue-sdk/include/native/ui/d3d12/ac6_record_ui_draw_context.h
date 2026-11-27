#pragma once
// AC6Recomp, E1.3: contexto de dibujo de la interfaz que no pinta: el ImmediateDrawer doble guarda los draws en
// el Frame de la composición Vulkan (native/ui/ac6_vk_compose.h). Código propio.

#include <native/ui/ac6_vk_compose.h>
#include <native/ui/presenter.h>

namespace rex::ui::d3d12 {

class Ac6RecordUIDrawContext final : public UIDrawContext {
 public:
  Ac6RecordUIDrawContext(Presenter& presenter, uint32_t width, uint32_t height, ac6::vk::compose::Frame& frame)
      : UIDrawContext(presenter, width, height), frame_(frame) {}
  ac6::vk::compose::Frame& frame() const { return frame_; }

 private:
  ac6::vk::compose::Frame& frame_;
};

}  // namespace rex::ui::d3d12
