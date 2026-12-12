#pragma once
// Menú de ajustes dentro del juego (F4, o LS + RS en el mando). Trabajo propio.

#include <cstdint>
#include <filesystem>

#include <rex/ui/imgui_dialog.h>

struct ImFont;
struct ImFontAtlas;

namespace ac6::menu {

// Fuente del menú; se añade al atlas de ImGui cuando el SDK lo construye.
void SetupFonts(ImFontAtlas* atlas);
// Fuente grande del menú (nullptr antes de SetupFonts).
ImFont* MenuFont();

// Sondeo del mando 0 (XINPUT_STATE del juego, memoria invitada). Abre/cierra el
// menú con LS + RS y, con el menú abierto, se queda el mando: el juego lo recibe
// en reposo. Se llama desde el gancho de XInputGetState.
void OnPadPoll(uint8_t* xinput_state);
// Abre el menú del port desde un menú del propio juego («OPCIONES DEL PORT» del menú principal).
void OpenFromGameMenu();
// En cada sondeo del jugador 1 (después del guion de prueba): pantallas de menú del juego.
void GameMenuTick(uint8_t* xinput_state);
bool OnMainMenuScreen();

// Idioma de los textos propios del port (ac6_menu_language).
bool MenuInEnglish();
// Guarda los ajustes como un cambio del menú (pruebas: paso "@guardar" de ac6_cvar_script).
void SaveSettings();

class SettingsMenu : public rex::ui::ImGuiDialog {
 public:
  SettingsMenu(rex::ui::ImGuiDrawer* drawer, std::filesystem::path config_path);
  ~SettingsMenu();

  bool IsVisible() const override;

 protected:
  void OnDraw(ImGuiIO& io) override;
};

}  // namespace ac6::menu
