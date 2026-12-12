#pragma once

#include <functional>
#include <memory>

#include <rex/ui/imgui_dialog.h>

namespace rex::ui {
class ImGuiDrawer;
}

namespace ac6::first_run {

// Pantalla de preparación del primer inicio (como en los juegos de PC actuales): antes de arrancar el juego, en su
// ventana, crea a toda velocidad los shaders y pipelines guardados y lee del disco los archivos del port, las
// texturas HD y los bloques de la imagen que el juego lee al empezar. Sale la primera vez, con un exe nuevo o al
// cambiar de tarjeta o controlador; en un disco mecánico, en cada inicio (solo la lectura del disco).
class PrepDialog final : public rex::ui::ImGuiDialog {
 public:
  explicit PrepDialog(rex::ui::ImGuiDrawer* drawer);
  ~PrepDialog();

  // En el hilo de la UI. Si hace falta preparar, empieza y llama a launch al terminar (desde el hilo de la UI con
  // post); si no, llama a launch ya.
  void Start(std::function<void()> launch, std::function<void(std::function<void()>)> post);
  // Al cerrar: detiene el hilo de preparación (no arranca el juego).
  void Stop();
  bool IsVisible() const override;

 protected:
  void OnDraw(ImGuiIO& io) override;

 private:
  struct State;
  std::unique_ptr<State> state_;
};

}  // namespace ac6::first_run
