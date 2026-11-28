#pragma once
// AC6Recomp, E5.3: sistema gráfico sin D3D12. El renderer Vulkan propio (src/vk) dibuja todo; el procesador de
// órdenes solo lee el anillo del juego (registros, vallas, interrupciones y esperas), avisa al renderer de cada draw
// y copia, y en cada intercambio entrega el número de cuadro al presentador (Ac6VkPresenter) con el plan del
// reescalado y el ritmo de la generación de cuadros, como hacía D3D12CommandProcessor::IssueSwapInternal en E1/E2.
// No se crea ningún dispositivo D3D12. Código propio.

#include <memory>
#include <string>

#include <rex/graphics/graphics_system.h>

namespace rex::graphics::d3d12 {

class Ac6VkGraphicsSystem final : public GraphicsSystem {
 public:
  Ac6VkGraphicsSystem();
  ~Ac6VkGraphicsSystem() override;
  std::string name() const override { return "Vulkan (AC6)"; }

 protected:
  void CreateProvider(bool with_presentation) override;
  std::unique_ptr<CommandProcessor> CreateCommandProcessor() override;
};

}  // namespace rex::graphics::d3d12
