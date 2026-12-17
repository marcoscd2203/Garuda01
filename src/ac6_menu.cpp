// Menú de ajustes dentro del juego (trabajo propio).
//
// F4 (o LS + RS en el mando) lo abre y lo cierra. Los ajustes son las cvars que
// también edita Configurar AC6; cada cambio se aplica al momento y se guarda en
// ac6recomp.toml. Los que solo se leen al arrancar llevan la marca «reinicio» y el
// pie del menú ofrece reiniciar el juego. La lista técnica de todas las cvars del
// SDK pasa a F6.
//
// Diseño: barra lateral de secciones, tarjetas con la ayuda siempre visible,
// interruptores y selectores ◀ ▶ (cómodos con el mando), página de rendimiento con
// la gráfica de tiempos de cuadro y página de sistema. Textos en español e inglés
// (ac6_menu_language: auto sigue el idioma del juego).

#include "ac6_menu.h"
#include "ac6_credits.h"
#include "ac6_media.h"
#include "ac6_quick.h"
#include "ac6_session_log.h"
#include "ac6_sysmon.h"
#include "render_hooks.h"
#include "ac6_autotest.h"
#include "ac6_aircraft16.h"
#include "ac6_backend_fixes/ac6_widescreen.h"
#include "vk/ac6_vk_glyphs.h"

#include <imgui.h>
#include <imgui_internal.h>
#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/memory.h>
#include <rex/ppc.h>
#include <rex/memory/utils.h>
#include <rex/filesystem/devices/disc_preload.h>
#include <rex/ui/keybinds.h>

#include <algorithm>
#include <chrono>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

REXCVAR_DEFINE_STRING(ac6_menu_language, "auto", "AC6",
                      "Idioma del menú F4: auto (el del juego), es o en");
REXCVAR_DEFINE_BOOL(ac6_menu_test_open, false, "AC6/Testing",
                    "Pruebas: abre el menú F4 (para comparar la interfaz sin teclado ni mando)");
REXCVAR_DEFINE_INT32(ac6_menu_test_page, -1, "AC6/Testing",
                     "Pruebas: página que abre ac6_menu_test_open (0 Pantalla, 2 Rendimiento, 6 Sistema; -1 la última)");
REXCVAR_DEFINE_BOOL(ac6_escape_quits, true, "AC6",
                    "ESC cierra el juego (no con el menú F4 abierto ni con teclado y ratón, "
                    "donde ESC es la pausa)");
REXCVAR_DEFINE_BOOL(ac6_pad_quit_combo, true, "AC6",
                    "Mando: BACK (Select) mantenido 3 s cierra el juego");
REXCVAR_DEFINE_BOOL(ac6_menu_in_game, true, "AC6",
                    "En los menús del juego (inicio, campaña, informe y hangar): «BACK  Opciones del port» arriba a la "
                    "derecha; BACK abre este menú");
REXCVAR_DECLARE(bool, ac6_kbm_enabled);
REXCVAR_DEFINE_STRING(ac6_pc_profile, "", "AC6",
                      "Perfil gráfico que eligió la medición al compilar el juego para esta PC (consola, rendimiento, "
                      "equilibrado, calidad o ultra). Lo escriben el compilador de Configurar AC6; el launcher y el "
                      "menú F4 lo marcan como «tu PC»");
REXCVAR_DEFINE_STRING(ac6_pc_profile_note, "", "AC6",
                      "Resumen de la medición al compilar (FPS y GPU de los perfiles medidos)");
REXCVAR_DEFINE_STRING(ac6_pc_hardware, "", "AC6",
                      "Huella del equipo para el que se eligió el perfil (GPU, memoria de vídeo y pantalla). Si cambia, "
                      "el launcher vuelve a elegir perfil y FPS para el equipo nuevo");

namespace ac6::menu {
namespace {

// ---------------------------------------------------------------- estado

std::atomic<bool> g_visible{false};
// Mando mientras el menú está abierto (lo escribe el hilo del juego).
std::atomic<uint32_t> g_pad_seq{0};
std::atomic<uint16_t> g_pad_buttons{0};
std::atomic<int32_t> g_pad_lx{0}, g_pad_ly{0};
std::atomic<bool> g_swallow_until_release{false};
// Pantallas de menú del juego (sin mundo 3D en marcha ni cinemática): BACK abre el menú del port.
std::atomic<bool> g_in_game_menu{false};

ImFont* g_font = nullptr;
ImFont* g_hint_font = nullptr;  // estrecha, para los avisos con el estilo del juego
std::filesystem::path g_config_path;
std::map<std::string, std::string> g_initial;  // valores al arrancar

constexpr uint16_t kDpadUp = 0x0001, kDpadDown = 0x0002, kDpadLeft = 0x0004,
                   kDpadRight = 0x0008, kStart = 0x0010, kBack = 0x0020, kLThumb = 0x0040,
                   kRThumb = 0x0080, kLB = 0x0100, kRB = 0x0200, kA = 0x1000,
                   kB = 0x2000, kX = 0x4000, kY = 0x8000;

// Cierre normal de la ventana del juego (guarda y apaga como el botón de cerrar). Vale desde
// cualquier hilo: busca la ventana principal visible del proceso.
void QuitGame(const char* why) {
#if defined(_WIN32)
  static std::atomic<bool> s_done{false};
  if (s_done.exchange(true)) return;
  HWND found = nullptr;
  EnumWindows(
      [](HWND w, LPARAM out) -> BOOL {
        DWORD pid = 0;
        GetWindowThreadProcessId(w, &pid);
        if (pid != GetCurrentProcessId() || GetWindow(w, GW_OWNER)) return TRUE;
        HWND* f = reinterpret_cast<HWND*>(out);
        if (!*f || IsWindowVisible(w)) *f = w;
        return IsWindowVisible(w) ? FALSE : TRUE;
      },
      reinterpret_cast<LPARAM>(&found));
  if (found) {
    REXLOG_WARN("AC6: {}, cerrando el juego", why);
    PostMessageW(found, WM_CLOSE, 0, 0);
  } else {
    s_done.store(false);
  }
#else
  (void)why;
#endif
}

// ---------------------------------------------------------------- textos

struct Tr {
  const char* es;
  const char* en;
};

bool g_en = false;  // idioma del menú de este cuadro
const char* L(const Tr& t) { return g_en && t.en ? t.en : t.es; }
const char* L(const char* es, const char* en) { return g_en ? en : es; }

// ---------------------------------------------------------------- ajustes

enum class Kind { kBool, kInt, kDouble, kChoice, kLanguage, kScale };

struct Choice {
  const char* value;
  Tr label;
};

struct Item {
  int page;
  Tr section;
  const char* cvar;  // vacío en los compuestos
  Tr label;
  Tr help;
  Kind kind;
  bool restart;
  double min = 0, max = 0;
  const char* fmt = nullptr;
  std::vector<Choice> choices;
  const char* when_cvar = nullptr;  // solo se muestra si when_cvar == when_value
  const char* when_value = nullptr;
};

struct Language {
  Tr label;
  int user_language;
  const char* disc;
};
const Language kLanguages[] = {
    {{"English", "English"}, 1, ""},
    {{"日本語 (japonés)", "日本語 (Japanese)"}, 2, ""},
    {{"Español (neutro, traducción propia)", "Spanish (neutral, own translation)"}, 5, ""},
    {{"Español (España, texto del disco)", "Spanish (Spain, disc text)"}, 1, "spanish"},
    {{"Français (texto del disco)", "French (disc text)"}, 1, "french"},
    {{"Deutsch (texto del disco)", "German (disc text)"}, 1, "german"},
    {{"Italiano (texto del disco)", "Italian (disc text)"}, 1, "italian"},
};

struct ScaleOption {
  double scale;
  Tr label;
};
// Escalas de la resolución interna (también fraccionarias).
const ScaleOption kScales[] = {
    {1.0, {"1x · 1280x720 (consola)", "1x · 1280x720 (console)"}},
    {1.25, {"1.25x · 1600x900 (Vulkan)", "1.25x · 1600x900 (Vulkan)"}},
    {1.5, {"1.5x · 1920x1080 (Vulkan)", "1.5x · 1920x1080 (Vulkan)"}},
    {2.0, {"2x · 2560x1440", "2x · 2560x1440"}},
    {2.5, {"2.5x · 3200x1800 (Vulkan)", "2.5x · 3200x1800 (Vulkan)"}},
    {3.0, {"3x · 3840x2160 (4K)", "3x · 3840x2160 (4K)"}},
    {4.0, {"4x · 5120x2880", "4x · 5120x2880"}}};

enum Page { kPantalla, kGraficos, kRendimiento, kJuego, kMods, kControles, kSistema };
struct PageInfo {
  Tr name;
  Tr desc;
};
const PageInfo kPages[] = {
    {{"Pantalla", "Display"},
     {"Ventana, velocidad de cuadros, sincronización y formato.",
      "Window, frame rate, sync and aspect ratio."}},
    {{"Gráficos", "Graphics"},
     {"Resolución, escalado, texturas, efectos y correcciones.",
      "Resolution, upscaling, textures, effects and fixes."}},
    {{"Rendimiento", "Performance"},
     {"Medición en directo y ajustes de CPU y GPU.", "Live measurement and CPU/GPU settings."}},
    {{"Juego", "Game"}, {"Idioma, sonido, inicio y guardado rápido.", "Language, sound, startup and quick save."}},
    {{"Mods", "Mods"}, {"HUD, misiles y munición.", "HUD, missiles and ammo."}},
    {{"Controles", "Controls"}, {"Mando, teclado y ratón.", "Gamepad, keyboard and mouse."}},
    {{"Sistema", "System"},
     {"Reinicio, valores por defecto y atajos.", "Restart, defaults and shortcuts."}},
};
constexpr int kPageCount = int(std::size(kPages));

const std::vector<Item>& Items() {
  static const std::vector<Item> items = [] {
    std::vector<Item> v;
    int page = 0;
    Tr section{"", ""};
    auto sec = [&](int p, Tr s) {
      page = p;
      section = s;
    };
    auto b = [&](const char* cvar, Tr label, Tr help, bool restart = false) {
      v.push_back({page, section, cvar, label, help, Kind::kBool, restart});
    };
    auto n = [&](const char* cvar, Tr label, Tr help, Kind kind, double mn, double mx,
                 const char* fmt, bool restart = false) {
      v.push_back({page, section, cvar, label, help, kind, restart, mn, mx, fmt});
    };
    auto c = [&](const char* cvar, Tr label, Tr help, std::vector<Choice> choices,
                 bool restart = false) {
      Item it{page, section, cvar, label, help, Kind::kChoice, restart};
      it.choices = std::move(choices);
      v.push_back(std::move(it));
    };
    auto when = [&](const char* cvar, const char* value) {
      v.back().when_cvar = cvar;
      v.back().when_value = value;
    };

    // ------------------------------------------------ Pantalla
    sec(kPantalla, {"VENTANA", "WINDOW"});
    b("fullscreen", {"Pantalla completa", "Fullscreen"},
      {"Pantalla completa sin bordes. F11 también la cambia al momento.",
       "Borderless fullscreen. F11 also toggles it instantly."},
      true);
    b("show_fps", {"Contador de FPS", "FPS counter"},
      {"Muestra los FPS en una esquina.", "Shows the FPS in a corner."});
    c("show_fps_corner", {"Esquina del contador", "Counter corner"},
      {"Dónde se dibuja el contador.", "Where the counter is drawn."},
      {{"0", {"Arriba a la izquierda", "Top left"}},
       {"1", {"Arriba a la derecha", "Top right"}},
       {"2", {"Abajo a la izquierda", "Bottom left"}},
       {"3", {"Abajo a la derecha", "Bottom right"}}});
    when("show_fps", "true");
    b("show_build_stamp", {"Sello de compilación", "Build stamp"},
      {"Muestra la versión de la compilación en pantalla.", "Shows the build version on screen."});

    sec(kPantalla, {"VELOCIDAD DE CUADROS", "FRAME RATE"});
    b("ac6_unlock_fps", {"Desbloquear FPS", "Unlock FPS"},
      {"Juega por encima de los 30 FPS de la consola, con la física corregida.",
       "Play above the console's 30 FPS, with corrected physics."});
    c("ac6_fps_target", {"FPS objetivo", "Target FPS"},
      {"Se aplica en vuelo (menús y cinemáticas van a 60). Para ver más de 60, el monitor debe ir a esa frecuencia.",
       "Applies in flight (menus and cutscenes run at 60). To see more than 60, the display must run at that rate."},
      {{"60", {"60 FPS", "60 FPS"}},
       {"0", {"Automático (refresco del monitor)", "Automatic (display refresh rate)"}},
       {"30", {"30 FPS (consola)", "30 FPS (console)"}},
       {"75", {"75 FPS (monitor de 75 Hz)", "75 FPS (75 Hz display)"}},
       {"90", {"90 FPS (monitor de 90 Hz)", "90 FPS (90 Hz display)"}},
       {"120", {"120 FPS (monitor de 120 Hz)", "120 FPS (120 Hz display)"}},
       {"144", {"144 FPS (monitor de 144 Hz)", "144 FPS (144 Hz display)"}}});
    when("ac6_unlock_fps", "true");
    b("ac6_dynamic_vblank", {"Menús y cinemáticas a 60 Hz", "Menus and cutscenes at 60 Hz"},
      {"Menús y cinemáticas a su ritmo original aunque el vuelo vaya más rápido.",
       "Menus and cutscenes keep their original pace even if flight runs faster."});
    b("ac6_cutscene_60", {"Cinemáticas del motor a 60 FPS", "Engine cutscenes at 60 FPS"},
      {"Calcula cámara y personajes en cada cuadro, al ritmo del sonido. Desactivada: 30 FPS, como en la "
       "consola. Necesita «Desbloquear FPS». Los vídeos del disco no cambian.",
       "Evaluates camera and characters every frame, in step with the audio. Off: 30 FPS, as on console. "
       "Needs \"Unlock FPS\". Disc videos are unaffected."});
    b("ac6_cutscene_clamp", {"Cinemáticas a su velocidad original", "Cutscenes at original speed"},
      {"Solo con las cinemáticas a 30 FPS: evita que vayan al doble de velocidad.",
       "Only with 30 FPS cutscenes: keeps them from running at double speed."});

    sec(kPantalla, {"SINCRONIZACIÓN", "SYNC"});
    c("ac6_reflex", {"NVIDIA Reflex", "NVIDIA Reflex"},
      {"Reduce el retraso del mando con tarjetas NVIDIA. Se nota más cuando la GPU va al máximo. Boost sube "
       "además los relojes de la GPU, solo mientras va al límite (si va sobrada, funciona como Activado).",
       "Lowers input lag on NVIDIA cards, mostly when the GPU is maxed out. Boost also raises GPU clocks, only "
       "while it is at its limit (otherwise it works as On)."},
      {{"off", {"Desactivado", "Off"}},
       {"on", {"Activado", "On"}},
       {"boost", {"Activado + Boost", "On + Boost"}}});
    c("ac6_frame_generation", {"Generación de cuadros (AMD FSR 3)", "Frame generation (AMD FSR 3)"},
      {"En vuelo, crea un cuadro entre cada dos del juego (con FSR 3.1.6, DLSS o XeSS). Necesita un monitor con "
       "el doble de Hz que los FPS del juego (si no, se pausa sola). Añade retraso al mando.",
       "In flight, creates a frame between every two game frames (with FSR 3.1.6, DLSS or XeSS). Needs a display "
       "with twice the game's FPS (otherwise it pauses itself). Adds input lag."},
      {{"false", {"Desactivada", "Off"}}, {"true", {"Activada", "On"}}});
    c("present_sync", {"Sincronización vertical", "Vertical sync"},
      {"Desactivada: mínima latencia, puede haber tearing sin G-Sync/FreeSync. Mailbox: sin "
       "tearing. FIFO: VSync clásico. Adaptativa: VSync que no espera si un cuadro llega tarde.",
       "Off: lowest latency, may tear without G-Sync/FreeSync. Mailbox: no tearing. FIFO: "
       "classic VSync. Adaptive: VSync that doesn't wait when a frame is late."},
      {{"inmediato", {"Desactivada", "Off"}},
       {"mailbox", {"Mailbox", "Mailbox"}},
       {"fifo", {"FIFO", "FIFO"}},
       {"adaptativo", {"Adaptativa", "Adaptive"}}});
    b("vsync", {"Límite al refresco del monitor", "Limit to monitor refresh"},
      {"Ritmo de presentación ligado al refresco de la pantalla.",
       "Presentation pace tied to the display refresh."},
      true);
    b("d3d12_allow_variable_refresh_rate_and_tearing",
      {"Refresco variable (G-Sync/FreeSync)", "Variable refresh (G-Sync/FreeSync)"},
      {"Permite el refresco variable y el tearing cuando la sincronización está desactivada.",
       "Allows variable refresh and tearing when sync is off."},
      true);
    c("d3d12_max_frame_latency", {"Cuadros en cola", "Queued frames"},
      {"Menos cuadros = menos latencia; más cuadros = ritmo más estable.",
       "Fewer frames = less latency; more frames = steadier pacing."},
      {{"1", {"1 (mínima latencia)", "1 (lowest latency)"}},
       {"2", {"2", "2"}},
       {"3", {"3 (más estable)", "3 (steadier)"}}},
      true);

    sec(kPantalla, {"FORMATO", "ASPECT RATIO"});
    b("ac6_widescreen", {"Panorámica en misión", "Widescreen in missions"},
      {"Ocupa toda la pantalla en las misiones en monitores más anchos que 16:9.",
       "Fills the screen in missions on monitors wider than 16:9."});
    b("ac6_widescreen_cinematics", {"Panorámica también en cinemáticas", "Widescreen cutscenes"},
      {"Las cinemáticas del motor usan también la vista ancha.",
       "Engine cutscenes also use the wide view."});
    n("ac6_fov_scale", {"Campo de visión en misión", "Field of view in missions"},
      {"Multiplica el campo de visión del juego en las misiones (1,00x = original). Las cinemáticas no cambian.",
       "Multiplies the game's field of view in missions (1.00x = original). Cutscenes are unchanged."},
      Kind::kDouble, 0.7, 1.6, "%.2fx");
    b("present_letterbox", {"Barras negras fuera de misión", "Letterbox outside missions"},
      {"Conserva el 16:9 en menús, hangar y vídeos (sin deformar la imagen).",
       "Keeps 16:9 in menus, hangar and videos (no stretching)."});
    sec(kPantalla, {"HDR", "HDR"});
    b("ac6_hdr", {"Salida HDR10", "HDR10 output"},
      {"Necesita una pantalla HDR y el HDR de Windows activado. Las luces fuertes se expanden hasta el brillo máximo.",
       "Needs an HDR display with Windows HDR turned on. Bright highlights are expanded up to the peak brightness."},
      true);
    n("ac6_hdr_paper_white", {"Brillo del blanco (nits)", "Paper white (nits)"},
      {"Brillo de la imagen normal del juego en HDR.", "Brightness of the game's normal image in HDR."},
      Kind::kDouble, 80.0, 500.0, "%.0f");
    n("ac6_hdr_peak", {"Brillo máximo (nits)", "Peak brightness (nits)"},
      {"El de tu pantalla. Igual que el blanco = sin expansión de luces.",
       "Your display's. Same as paper white = no highlight expansion."},
      Kind::kDouble, 200.0, 4000.0, "%.0f");

    // ------------------------------------------------ Gráficos
    sec(kGraficos, {"RESOLUCIÓN Y ESCALADO", "RESOLUTION AND UPSCALING"});
    v.push_back({kGraficos, section, "", {"Resolución interna", "Internal resolution"},
                 {"Multiplica la resolución de dibujo del juego (1x = 1280x720). Es lo que más "
                  "carga la GPU.",
                  "Multiplies the game's render resolution (1x = 1280x720). It's the biggest "
                  "GPU cost."},
                 Kind::kScale, true});
    c("present_effect", {"Escalado", "Upscaling"},
      {"Cómo se lleva la imagen a tu pantalla. Los temporales (FSR 3.1.6, DLSS, XeSS) combinan "
       "cuadros: bordes más limpios y la interfaz nítida. Los demás son espaciales, más ligeros.",
       "How the image reaches your screen. Temporal ones (FSR 3.1.6, DLSS, XeSS) combine frames: "
       "cleaner edges and a crisp interface. The rest are spatial and lighter."},
      {{"bilinear", {"Bilineal (suave)", "Bilinear (soft)"}},
       {"lanczos", {"Lanczos", "Lanczos"}},
       {"cas", {"AMD CAS", "AMD CAS"}},
       {"fsr", {"AMD FSR 1.0", "AMD FSR 1.0"}},
       {"fsr3", {"AMD FSR 3.1.6", "AMD FSR 3.1.6"}},
       {"dlss", {"NVIDIA DLSS (temporal)", "NVIDIA DLSS (temporal)"}},
       {"xess", {"Intel XeSS (temporal)", "Intel XeSS (temporal)"}},
       {"nis", {"NVIDIA NIS", "NVIDIA NIS"}}},
      true);
    c("ac6_upscale_quality", {"Calidad del reescalado", "Upscaling quality"},
      {"Con FSR, DLSS, XeSS o NIS y el motor Vulkan, fija la resolución interna según tu pantalla (menos resolución, "
       "más rendimiento). Manual: usa la resolución interna elegida arriba.",
       "With FSR, DLSS, XeSS or NIS and the Vulkan engine, sets the internal resolution from your screen (lower "
       "resolution, more performance). Manual: uses the internal resolution chosen above."},
      {{"manual", {"Manual", "Manual"}},
       {"native", {"Nativa (solo antialiasing)", "Native (antialiasing only)"}},
       {"quality", {"Calidad (1.5x)", "Quality (1.5x)"}},
       {"balanced", {"Equilibrado (1.7x)", "Balanced (1.7x)"}},
       {"performance", {"Rendimiento (2x)", "Performance (2x)"}},
       {"ultra", {"Ultrarrendimiento (3x)", "Ultra performance (3x)"}}},
      true);
    n("present_cas_additional_sharpness", {"Nitidez de CAS", "CAS sharpness"},
      {"Nitidez adicional de AMD CAS.", "Extra AMD CAS sharpness."}, Kind::kDouble, 0.0, 1.0,
      "%.2f");
    when("present_effect", "cas");
    n("present_fsr_sharpness_reduction", {"Suavizado de FSR 1.0", "FSR 1.0 softening"},
      {"Reducción de nitidez de FSR en pasos (0 = la más nítida).",
       "FSR sharpness reduction in stops (0 = sharpest)."},
      Kind::kDouble, 0.0, 2.0, "%.2f");
    when("present_effect", "fsr");
    n("ac6_nis_sharpness", {"Nitidez de NIS", "NIS sharpness"},
      {"Nitidez de NVIDIA Image Scaling.", "NVIDIA Image Scaling sharpness."}, Kind::kDouble, 0.0, 1.0,
      "%.2f");
    when("present_effect", "nis");
    n("ac6_fsr3_sharpness", {"Nitidez de FSR 3.1.6", "FSR 3.1.6 sharpness"},
      {"Nitidez adicional de FSR 3.1.6 (0 = ninguna).", "Extra FSR 3.1.6 sharpness (0 = none)."},
      Kind::kDouble, 0.0, 1.0, "%.2f");
    when("present_effect", "fsr3");

    sec(kGraficos, {"TEXTURAS", "TEXTURES"});
    c("anisotropic_override", {"Filtrado anisotrópico", "Anisotropic filtering"},
      {"Texturas más nítidas vistas en ángulo (el suelo desde el avión).",
       "Sharper textures at an angle (the ground from the plane)."},
      {{"-1", {"Según el juego", "Game default"}},
       {"0", {"Desactivado", "Off"}},
       {"1", {"1x", "1x"}},
       {"2", {"2x", "2x"}},
       {"3", {"4x", "4x"}},
       {"4", {"8x", "8x"}},
       {"5", {"16x", "16x"}}});
    b("ac6_terrain_hd", {"Terreno en alta definición", "HD terrain"},
      {"Texturas del terreno a más resolución. Cuesta GPU.",
       "Higher-resolution terrain textures. Costs GPU."},
      true);
    b("ac6_remaster", {"Texturas remasterizadas", "Remastered textures"},
      {"Sí: menús, hangar y briefings con texturas tres veces más detalladas (creadas desde tu ISO). "
       "No: las texturas originales de la consola. Recomendado: sí.",
       "On: menus, hangar and briefings with textures three times more detailed (made from your ISO). "
       "Off: the original console textures. Recommended: on."},
      true);
    b("ac6_texture_swaps_replace_enabled", {"Cargar mis texturas (mods)", "Load my textures (mods)"},
      {"Solo para mods: usa tus DDS de override/textures y mods/<mod>/textures. Sin archivos no cambia nada.",
       "Mods only: uses your DDS files from override/textures and mods/<mod>/textures. Without files it changes nothing."},
      true);
    b("ac6_texture_swaps_dump_enabled", {"Volcar texturas (crear mods)", "Dump textures (make mods)"},
      {"Guarda cada textura del juego como DDS para editarla. Ocupa disco; déjalo apagado para jugar.",
       "Saves every game texture as DDS to edit it. Uses disk space; leave it off to play."},
      true);

    sec(kGraficos, {"DISTANCIA DE DIBUJADO", "DRAW DISTANCE"});
    n("ac6_lod_scale", {"Distancia de dibujado", "Draw distance"},
      {"Los modelos conservan su detalle y los edificios aparecen hasta k veces más lejos "
       "(1x = consola). Cuesta CPU y GPU.",
       "Models keep their detail and buildings appear up to k times farther (1x = console). "
       "Costs CPU and GPU."},
      Kind::kDouble, 1.0, 4.0, "%.1fx");

    sec(kGraficos, {"EFECTOS", "EFFECTS"});
    b("ac6_fullres_effects", {"Efectos a resolución completa", "Full-resolution effects"},
      {"Humo, explosiones y nubes a la resolución completa en lugar de a la mitad.",
       "Smoke, explosions and clouds at full resolution instead of half."},
      true);
    b("ac6_effect_mode_fix", {"Corrección del modo de efectos", "Effect mode fix"},
      {"Corrige el modo de mezcla de algunos efectos.", "Fixes the blend mode of some effects."},
      true);
    b("present_dither", {"Tramado (menos bandas de color)", "Dithering (less banding)"},
      {"Reduce las bandas en degradados como el cielo.", "Reduces banding in gradients like the sky."},
      true);

    c("ac6_exposure_speed", {"Adaptación del brillo", "Brightness adaptation"},
      {"La exposición automática del juego aclara u oscurece la imagen según la luz (mirar al sol, al suelo, a las "
       "lámparas del hangar). Más lenta = cambios de brillo más suaves.",
       "The game's auto exposure brightens or darkens the picture with the light in view. Slower = gentler changes."},
      {{"1", {"Original", "Original"}},
       {"0.5", {"Suave", "Gentle"}},
       {"0.25", {"Muy suave", "Very gentle"}}});

    sec(kGraficos, {"CORRECCIONES", "FIXES"});
    b("ac6_fix_scaling", {"Escalado de superficies", "Surface scaling"},
      {"Corrige las copias de superficies al subir la resolución.",
       "Fixes surface copies at higher resolutions."},
      true);
    b("ac6_fix_deswizzle", {"Texturas reordenadas", "Texture deswizzle"},
      {"Corrige texturas mal ordenadas en memoria.", "Fixes textures laid out wrongly in memory."},
      true);
    b("ac6_fix_dof", {"Profundidad de campo", "Depth of field"},
      {"Corrige el desenfoque de profundidad a alta resolución.",
       "Fixes depth-of-field blur at high resolution."},
      true);
    b("ac6_fix_water_line", {"Línea del agua", "Water line"},
      {"Elimina la línea visible en el horizonte del agua.",
       "Removes the visible seam on the water horizon."},
      true);
    b("ac6_fix_trails", {"Estelas", "Trails"},
      {"Corrige las estelas de misiles y aviones.", "Fixes missile and aircraft trails."}, true);
    b("ac6_fix_flare_flicker", {"Parpadeo de luces", "Light flicker"},
      {"Las luces y destellos se atenúan al taparse en vez de encenderse y apagarse. Al reiniciar.",
       "Lights and flares fade when covered instead of switching on and off. After restart."}, true);
    b("ac6_flare_drop_quad2", {"Destellos", "Flares"},
      {"Corrige los destellos de luz duplicados.", "Fixes duplicated light flares."}, true);

    // ------------------------------------------------ Rendimiento
    sec(kRendimiento, {"CPU Y GPU", "CPU AND GPU"});
    b("ac6_performance_mode", {"Modo rendimiento", "Performance mode"},
      {"Atajos del port que ahorran CPU y GPU sin cambiar la imagen.",
       "Port shortcuts that save CPU and GPU without changing the image."},
      true);
    c("ac6_gpu_wait_yield", {"Espera a la GPU", "GPU wait"},
      {"Cómo espera la CPU a la GPU. Espera activa: menos latencia, más consumo.",
       "How the CPU waits for the GPU. Busy wait: less latency, more power."},
      {{"0", {"Espera activa", "Busy wait"}},
       {"1", {"Ceder el núcleo", "Yield the core"}},
       {"2", {"Ceder y dormir", "Yield and sleep"}},
       {"3", {"Ceder solo fuera del vuelo", "Yield outside flight only"}}});
    b("ac6_frame_handoff_order", {"Orden del relevo de cuadro", "Frame hand-off order"},
      {"Despierta al hilo de render después de que el juego avance de cuadro. Evita capas 2D "
       "con texturas cambiadas a muchos FPS.",
       "Wakes the render thread after the game advances its frame. Avoids 2D layers with "
       "swapped textures at high FPS."});

    // ------------------------------------------------ Juego
    sec(kJuego, {"IDIOMA", "LANGUAGE"});
    v.push_back({kJuego, section, "", {"Idioma del juego", "Game language"},
                 {"Los idiomas «texto del disco» son los textos europeos del disco USA: las voces "
                  "y los vídeos siguen en inglés.",
                  "\"Disc text\" languages are the European texts on the USA disc: voices and "
                  "videos stay in English."},
                 Kind::kLanguage, true});
    c("ac6_menu_language", {"Idioma de este menú", "Menu language"},
      {"Automático usa el idioma del juego.", "Automatic follows the game language."},
      {{"auto", {"Automático", "Automatic"}},
       {"es", {"Español", "Español"}},
       {"en", {"English", "English"}}});
    sec(kJuego, {"ESTABILIDAD", "STABILITY"});
    b("ac6_crash_guards", {"Protecciones contra crashes", "Crash guards"},
      {"Evita dos crashes del juego: el parte de daños de una unidad ya eliminada y letras sin "
       "glifo en el HUD con idiomas europeos.",
       "Avoids two game crashes: the damage report of a removed unit and missing glyphs in the "
       "HUD with European languages."});
    sec(kJuego, {"INICIO", "STARTUP"});
    b("ac6_skip_intro", {"Saltar la intro", "Skip intro"},
      {"Va directo a la pantalla de título.", "Goes straight to the title screen."}, true);
    sec(kJuego, {"GUARDADO RÁPIDO", "QUICK SAVE"});
    b("ac6_quick_slots", {"Ranuras de guardado rápido (F5 / F9)", "Quick save slots (F5 / F9)"},
      {"F5 copia tu partida en una ranura con fecha; F9 restaura la última (lo actual queda en "
       "otra ranura) y se carga desde la pantalla de título. Guarda lo que guarda el juego: el "
       "progreso entre misiones, no el vuelo.",
       "F5 copies your save into a dated slot; F9 restores the latest one (the current save is "
       "kept in another slot) and it loads from the title screen. It stores what the game saves: "
       "progress between missions, not the flight."});
    n("ac6_quick_slots_max", {"Ranuras que se conservan", "Slots kept"},
      {"Las ranuras más viejas se borran al pasar de este número.",
       "The oldest slots are deleted beyond this number."},
      Kind::kInt, 1, 50, "%d");
    when("ac6_quick_slots", "true");
    b("ac6_quick_retry", {"Reintento rápido de misión (F7)", "Quick mission retry (F7)"},
      {"En vuelo, F7 reinicia la misión desde el principio (como RETRY del menú de pausa).",
       "In flight, F7 restarts the mission from the beginning (like RETRY in the pause menu)."});
    sec(kJuego, {"VIDEO Y CAPTURAS", "VIDEO AND SCREENSHOTS"});
    b("ac6_media_keys", {"Grabar video (F8) y capturas (F12)", "Record video (F8) and screenshots (F12)"},
      {"F8 empieza y termina un video MP4 con sonido en la carpeta videos; F12 guarda una captura PNG "
       "en la carpeta capturas. Se graba el juego a su resolución interna, sin este menú ni los avisos.",
       "F8 starts and stops an MP4 video with sound in the videos folder; F12 saves a PNG screenshot "
       "in the capturas folder. The game is recorded at its internal resolution, without this menu or "
       "the notices."});
    n("ac6_video_quality", {"Calidad del video (%)", "Video quality (%)"},
      {"Más calidad ocupa más: al 100 %, unos 190 MB por minuto a 1440p.",
       "Higher quality takes more space: at 100%, about 190 MB per minute at 1440p."},
      Kind::kInt, 25, 300, "%d");
    when("ac6_media_keys", "true");
    b("ac6_session_log", {"Registro de rendimiento", "Performance log"},
      {"Al cerrar el juego apunta los FPS, los tirones y la memoria de la sesión en la carpeta "
       "rendimiento (resumen.txt e historial.csv).",
       "When the game closes, it writes the FPS, stutters and memory of the session to the "
       "rendimiento folder (resumen.txt and historial.csv)."}, true);

    // ------------------------------------------------ Mods
    sec(kMods, {"HUD", "HUD"});
    b("ac6_health_bar", {"Barra de vida del avión", "Aircraft health bar"},
      {"Sustituye la barra del cañón del HUD por la salud de tu avión.",
       "Replaces the HUD gun bar with your aircraft's health."});
    b("ac6_speed_bar", {"Barra de velocidad", "Speed bar"},
      {"Dibuja la velocidad como una barra.", "Draws the speed as a bar."});
    b("ac6_target_health_bars", {"Barras de salud de los blancos", "Target health bars"},
      {"Muestra la salud de aviones aliados y enemigos.",
       "Shows the health of allied and enemy aircraft."});
    sec(kMods, {"VUELO", "FLIGHT"});
    b("ac6_flight_stability", {"Estabilidad del F-2A y el CFA-44", "F-2A and CFA-44 stability"},
      {"Pierden menos velocidad en los giros de alta G (LB+RB), como el F-15E. Solo tu avión; el resto no cambia.",
       "They lose less speed in high-G turns (LB+RB), like the F-15E. Only your aircraft; the rest are unchanged."});
    sec(kMods, {"MISILES", "MISSILES"});
    b("ac6_missile_mod_enabled", {"Guiado y alcance de misiles", "Missile guidance and range"},
      {"Activa los dos ajustes siguientes. Apagado, los misiles son los originales.",
       "Enables the next two settings. Off, missiles are the originals."});
    n("ac6_missile_guidance_percent", {"Guiado de misiles comunes", "Standard missile guidance"},
      {"Giro y cono de seguimiento respecto al original (100 % = original).",
       "Turn rate and tracking cone vs. the original (100% = original)."},
      Kind::kInt, 100, 300, "%d %%");
    when("ac6_missile_mod_enabled", "true");
    n("ac6_missile_lock_range_percent", {"Alcance de fijación", "Lock-on range"},
      {"Distancia de fijación de tus armas respecto a la original.",
       "Lock-on distance of your weapons vs. the original."},
      Kind::kInt, 100, 300, "%d %%");
    when("ac6_missile_mod_enabled", "true");
    sec(kMods, {"MUNICIÓN", "AMMO"});
    b("ac6_ammo_infinite_gun", {"Cañón infinito", "Infinite gun"},
      {"No se gasta la munición del cañón.", "Gun ammo is never used up."});
    b("ac6_ammo_infinite_missiles", {"Misiles comunes infinitos", "Infinite standard missiles"},
      {"No se gastan los misiles comunes.", "Standard missiles are never used up."});
    b("ac6_ammo_infinite_special", {"Arma especial infinita", "Infinite special weapon"},
      {"No se gasta el arma especial (botón B).", "The special weapon (B button) is never used up."});
    n("ac6_ammo_extra_gun", {"Cañón extra", "Extra gun ammo"},
      {"Munición de cañón extra al empezar la misión.", "Extra gun ammo at mission start."},
      Kind::kInt, 0, 500, "+%d %%");
    n("ac6_ammo_extra_missiles", {"Misiles comunes extra", "Extra standard missiles"},
      {"Misiles comunes extra al empezar la misión.", "Extra standard missiles at mission start."},
      Kind::kInt, 0, 150, "+%d %%");
    n("ac6_ammo_extra_special", {"Arma especial extra", "Extra special weapon"},
      {"Arma especial extra al empezar la misión.", "Extra special weapon at mission start."},
      Kind::kInt, 0, 500, "+%d %%");

    // ------------------------------------------------ Controles
    sec(kControles, {"MANDO", "GAMEPAD"});
    c("ac6_pad_glyphs", {"Iconos de botones", "Button icons"},
      {"Automático: los del mando que estés usando (Xbox Series, PlayStation o Switch; un mando de Xbox 360 "
       "o el teclado dejan los originales). Con un mando de Switch los botones van por posición: el de "
       "abajo (B) hace de A de Xbox.",
       "Automatic: those of the controller you are using (Xbox Series, PlayStation or Switch; an Xbox 360 "
       "controller or the keyboard keep the originals). On a Switch controller buttons go by position: the "
       "bottom one (B) acts as the Xbox A."},
      {{"auto", {"Automático", "Automatic"}},
       {"xbox360", {"Xbox 360 (originales)", "Xbox 360 (original)"}},
       {"xboxseries", {"Xbox Series", "Xbox Series"}},
       {"playstation", {"PlayStation", "PlayStation"}},
       {"switch", {"Nintendo Switch", "Nintendo Switch"}}});
    n("ac6_pad_sensitivity", {"Sensibilidad de los sticks", "Stick sensitivity"},
      {"100 % = como el juego.", "100% = game default."}, Kind::kInt, 10, 300, "%d %%");
    n("ac6_pad_deadzone_left", {"Zona muerta stick izquierdo", "Left stick deadzone"},
      {"Zona muerta radial (0 = la del juego).", "Radial deadzone (0 = game default)."},
      Kind::kInt, 0, 90, "%d %%");
    n("ac6_pad_deadzone_right", {"Zona muerta stick derecho", "Right stick deadzone"},
      {"Zona muerta radial (0 = la del juego).", "Radial deadzone (0 = game default)."},
      Kind::kInt, 0, 90, "%d %%");
    n("ac6_pad_trigger_deadzone", {"Zona muerta de los gatillos", "Trigger deadzone"},
      {"Recorrido de los gatillos que no cuenta.", "Trigger travel that is ignored."},
      Kind::kInt, 0, 90, "%d %%");
    const std::vector<Choice> invert = {{"0", {"No", "No"}},
                                        {"1", {"Horizontal", "Horizontal"}},
                                        {"2", {"Vertical", "Vertical"}},
                                        {"3", {"Ambos", "Both"}}};
    c("ac6_pad_invert_left", {"Invertir stick izquierdo", "Invert left stick"},
      {"Cambia el sentido en que responde el avión.", "Flips how the aircraft responds."}, invert);
    c("ac6_pad_invert_right", {"Invertir stick derecho", "Invert right stick"},
      {"Cambia el sentido en que gira la cámara.", "Flips how the camera turns."}, invert);
    sec(kControles, {"TECLADO Y RATÓN", "KEYBOARD AND MOUSE"});
    b("ac6_kbm_enabled", {"Teclado y ratón", "Keyboard and mouse"},
      {"Activa los controles de teclado y ratón (las teclas se editan en ac6_input.toml o en "
       "Configurar AC6).",
       "Enables keyboard and mouse controls (keys are edited in ac6_input.toml or in "
       "Configurar AC6)."});
    b("ac6_kbm_padless", {"Sin mando conectado", "No gamepad connected"},
      {"Juega con teclado y ratón aunque no haya mando.",
       "Play with keyboard and mouse even without a gamepad."});
    when("ac6_kbm_enabled", "true");
    b("ac6_menu_in_game", {"Opciones del port en los menús del juego", "Port options in the game menus"},
      {"«OPCIONES DEL PORT» en el menú principal, y BACK (Select) en los menús del juego (campaña, informe, hangar) abre este menú.",
       "«PORT OPTIONS» on the main menu; BACK (Select) opens this menu on the game menus (campaign, briefing, hangar)."});
    b("ac6_pad_quit_combo", {"BACK (Select) mantenido cierra el juego", "Holding BACK (Select) quits the game"},
      {"Mantén BACK (Select) 3 segundos para cerrar el juego.",
       "Hold BACK (Select) for 3 seconds to quit the game."});
    b("ac6_escape_quits", {"ESC cierra el juego", "ESC quits the game"},
      {"Sin teclado y ratón, la tecla ESC cierra el juego. Con teclado y ratón ESC es la pausa.",
       "Without keyboard and mouse, the ESC key quits the game. With keyboard and mouse ESC is "
       "pause."});
    n("ac6_cursor_hide_seconds", {"Ocultar el cursor tras", "Hide cursor after"},
      {"Segundos sin mover el ratón antes de ocultar el cursor.",
       "Seconds without mouse movement before hiding the cursor."},
      Kind::kDouble, 0.0, 30.0, "%.0f s");

    // ------------------------------------------------ Audio
    sec(kJuego, {"SONIDO", "SOUND"});
    b("audio_mute", {"Silenciar", "Mute"},
      {"Silencia todo el sonido del juego.", "Mutes all game sound."});
    return v;
  }();
  return items;
}

// ---------------------------------------------------------------- cvars

std::string Get(const char* name) { return rex::cvar::GetFlagByName(name); }
bool GetBool(const char* name) { return Get(name) == "true"; }
double GetNum(const char* name) { return std::strtod(Get(name).c_str(), nullptr); }

// Sincronización con Configurar AC6, que edita el mismo ac6recomp.toml. El guardado del SDK combina con el
// archivo (conserva las líneas del launcher) y lo reemplaza de golpe; aquí un hilo mira cada medio segundo si
// el archivo cambió por fuera y aplica solo lo que cambió (lo de «reinicio» queda pendiente de reinicio).
std::mutex g_config_mutex;
std::filesystem::file_time_type g_config_time{};
uintmax_t g_config_size = 0;

void StampConfig(std::filesystem::file_time_type& time, uintmax_t& size) {
  std::error_code ec;
  time = std::filesystem::last_write_time(g_config_path, ec);
  if (ec) time = {};
  size = std::filesystem::file_size(g_config_path, ec);
  if (ec) size = 0;
}

void WatchConfig() {
  std::thread([] {
    for (;;) {
      std::this_thread::sleep_for(std::chrono::milliseconds(500));
      std::lock_guard lock(g_config_mutex);
      std::filesystem::file_time_type time;
      uintmax_t size;
      StampConfig(time, size);
      if (time == g_config_time && size == g_config_size) continue;
      g_config_time = time;
      g_config_size = size;
      if (time == std::filesystem::file_time_type{}) continue;  // borrado: se queda lo que hay
      const std::vector<std::string> changed = rex::cvar::ReloadConfig(g_config_path);
      if (changed.empty()) continue;
      std::string names;
      for (const std::string& n : changed) names += (names.empty() ? "" : ", ") + n;
      REXLOG_WARN("AC6 ajustes: ac6recomp.toml cambió fuera del juego (Configurar AC6); aplicados: {}", names);
    }
  }).detach();
}

void Save() {
  if (g_config_path.empty()) return;
  std::lock_guard lock(g_config_mutex);
  rex::cvar::SaveConfig(g_config_path);
  StampConfig(g_config_time, g_config_size);
}

void Set(const char* name, const std::string& value) {
  if (!rex::cvar::SetFlagByName(name, value))
    REXLOG_WARN("AC6 menú: no se pudo poner {} = {}", name, value);
}

bool SameNumber(const std::string& a, const std::string& b) {
  return std::fabs(std::strtod(a.c_str(), nullptr) - std::strtod(b.c_str(), nullptr)) < 1e-6;
}

bool IsNumber(const std::string& s) {
  return !s.empty() && s.find_first_not_of("-0123456789.") == std::string::npos;
}

int LanguageIndex() {
  const int ul = int(GetNum("user_language"));
  const std::string disc = Get("ac6_disc_text_language");
  for (int i = 3; i < int(std::size(kLanguages)); ++i)
    if (disc == kLanguages[i].disc) return i;
  return ul == 2 ? 1 : ul == 5 ? 2 : 0;
}

bool ReadMenuInEnglish() {
  const std::string m = Get("ac6_menu_language");
  if (m == "en") return true;
  if (m == "es") return false;
  const int lang = LanguageIndex();
  return !(lang == 2 || lang == 3);  // español neutro o del disco
}

std::vector<const char*> CvarsOf(const Item& it) {
  if (it.kind == Kind::kLanguage) return {"user_language", "ac6_disc_text_language"};
  if (it.kind == Kind::kScale) return {"draw_resolution_scale_x", "draw_resolution_scale_y", "ac6_vk_scale"};
  return {it.cvar};
}

bool Visible(const Item& it) { return !it.when_cvar || Get(it.when_cvar) == it.when_value; }

bool PendingRestart(const Item& it) {
  if (!it.restart) return false;
  for (const char* c : CvarsOf(it)) {
    auto f = g_initial.find(c);
    if (f != g_initial.end() && f->second != Get(c)) return true;
  }
  return false;
}

bool Modified(const Item& it) {
  for (const char* c : CvarsOf(it))
    if (rex::cvar::HasNonDefaultValue(c)) return true;
  return false;
}

void ResetItem(const Item& it) {
  for (const char* c : CvarsOf(it)) rex::cvar::ResetToDefault(c);
}

// Opciones de los selectores (elecciones, idioma y escala).
int Options(const Item& it, std::vector<const char*>& labels) {
  labels.clear();
  switch (it.kind) {
    case Kind::kChoice: {
      const std::string cur = Get(it.cvar);
      int sel = -1;
      for (size_t i = 0; i < it.choices.size(); ++i) {
        labels.push_back(L(it.choices[i].label));
        if (cur == it.choices[i].value ||
            (IsNumber(cur) && IsNumber(it.choices[i].value) && SameNumber(cur, it.choices[i].value)))
          sel = int(i);
      }
      return sel;
    }
    case Kind::kLanguage:
      for (const auto& l : kLanguages) labels.push_back(L(l.label));
      return LanguageIndex();
    case Kind::kScale: {
      double cur = GetNum("ac6_vk_scale");
      if (cur <= 0 && GetNum("draw_resolution_scale_x") == GetNum("draw_resolution_scale_y"))
        cur = GetNum("draw_resolution_scale_x");
      int sel = -1, n = 0;
      for (const auto& s : kScales) {
        labels.push_back(L(s.label));
        if (std::abs(cur - s.scale) < 0.005) sel = n;
        ++n;
      }
      return sel;
    }
    default:
      return -1;
  }
}

void SetScale(double scale) {
  const int whole = int(scale);
  Set("draw_resolution_scale_x", std::to_string(whole));
  Set("draw_resolution_scale_y", std::to_string(whole));
  Set("ac6_vk_scale", scale == whole ? "0" : (scale == 1.25 ? "1.25" : scale == 1.5 ? "1.5" : "2.5"));
}

void ApplyOption(const Item& it, int i) {
  switch (it.kind) {
    case Kind::kChoice:
      Set(it.cvar, it.choices[i].value);
      if (std::string(it.cvar) == "ac6_fps_target") {
        // Como el launcher: por encima de 60 FPS el techo de la simulación sube a ese ritmo; con 60 o
        // 30, vuelve a 60.
        const double target = std::strtod(it.choices[i].value, nullptr);
        const double ceiling = GetNum("ac6_max_sim_fps");
        // Automático: techo 240 (el juego toma el refresco del monitor por debajo de ese techo).
        const char* wanted = target > 60 ? it.choices[i].value : target == 0 ? "240" : "60";
        if (ceiling != std::strtod(wanted, nullptr)) Set("ac6_max_sim_fps", wanted);
      }
      break;
    case Kind::kLanguage:
      Set("user_language", std::to_string(kLanguages[i].user_language));
      Set("ac6_disc_text_language", kLanguages[i].disc);
      break;
    case Kind::kScale:
      SetScale(kScales[i].scale);
      break;
    default:
      break;
  }
  Save();
}

// Los mismos perfiles que «Configurar AC6» (Profiles de Config.cs).
struct Preset {
  Tr name;
  Tr desc;
  Tr help;
  const char* effect;
  const char* quality;
  double scale;
  bool terrain, fullfx, remaster;
  const char* aniso;
  double lod;
};
const Preset kPresets[] = {
    {{"Consola", "Console"}, {"720p · original", "720p · original"},
     {"La imagen de la Xbox 360, sin mejoras. La que menos consume.",
      "The Xbox 360 image, no enhancements. Uses the least power."},
     "bilinear", "manual", 1.0, false, false, false, "-1", 1.0},
    {{"Rendimiento", "Performance"}, {"FSR 3 · 1/2 · AF 4x", "FSR 3 · 1/2 · AF 4x"},
     {"Para equipos modestos o portátiles: se dibuja a la mitad de la pantalla y FSR la amplía.",
      "For modest PCs or handhelds: renders at half the screen size and FSR enlarges it."},
     "fsr3", "performance", 1.0, false, false, false, "2", 1.0},
    {{"Equilibrado", "Balanced"}, {"FSR 3 · 1/1,5 · HD", "FSR 3 · 1/1.5 · HD"},
     {"Buena imagen con una GPU media: terreno HD y FSR en calidad.",
      "Good image on a mid-range GPU: HD terrain and FSR quality."},
     "fsr3", "quality", 1.0, true, false, false, "4", 1.0},
    {{"Calidad", "Quality"}, {"Nativa · HD · AF 16x", "Native · HD · AF 16x"},
     {"A la resolución de tu pantalla, con todo el detalle y antialiasing temporal.",
      "At your screen's resolution, with full detail and temporal antialiasing."},
     "fsr3", "native", 1.0, true, true, true, "5", 1.5},
    {{"Ultra", "Ultra"}, {"4K · detalle máximo", "4K · max detail"},
     {"Se dibuja a 4K y se reduce a tu pantalla, con más distancia. Solo GPU potentes.",
      "Renders at 4K and shrinks it to your screen, with longer distance. Powerful GPUs only."},
     "lanczos", "manual", 3.0, true, true, true, "5", 2.0},
};

// DLSS y XeSS hacen el papel del FSR 3.1.6 de los perfiles (mismo coste): cuentan como el mismo perfil y, si ya
// se usan, elegir un perfil no los cambia. Igual que en Configurar AC6 (SameEffect).
bool IsTemporal(const std::string& e) { return e == "fsr3" || e == "dlss" || e == "xess"; }
bool SameEffect(const std::string& current, const char* preset) {
  return current == preset || (std::strcmp(preset, "fsr3") == 0 && IsTemporal(current));
}

void ApplyPreset(int preset) {
  const Preset& p = kPresets[preset];
  SetScale(p.scale);
  Set("ac6_upscale_quality", p.quality);
  if (!(std::strcmp(p.effect, "fsr3") == 0 && IsTemporal(Get("present_effect")))) Set("present_effect", p.effect);
  Set("anisotropic_override", p.aniso);
  Set("ac6_fullres_effects", p.fullfx ? "true" : "false");
  Set("ac6_terrain_hd", p.terrain ? "true" : "false");
  Set("ac6_remaster", p.remaster ? "true" : "false");
  Set("ac6_lod_scale", std::to_string(p.lod));
  Save();
}

bool PresetActive(const Preset& p) {
  if (!SameEffect(Get("present_effect"), p.effect) || Get("ac6_upscale_quality") != p.quality) return false;
  if (std::strcmp(p.quality, "manual") == 0) {
    const double vk = GetNum("ac6_vk_scale");
    if (std::fabs((vk > 0 ? vk : GetNum("draw_resolution_scale_x")) - p.scale) > 1e-3) return false;
  }
  return Get("anisotropic_override") == p.aniso && GetBool("ac6_fullres_effects") == p.fullfx &&
         GetBool("ac6_terrain_hd") == p.terrain && GetBool("ac6_remaster") == p.remaster &&
         std::fabs(GetNum("ac6_lod_scale") - p.lod) < 1e-3;
}

// Ajustes que casi nadie necesita tocar: plegados bajo «Opciones avanzadas».
bool Advanced(const Item& it) {
  static const std::set<std::string> names = {
      "show_build_stamp", "ac6_dynamic_vblank", "ac6_cutscene_clamp", "vsync",
      "d3d12_allow_variable_refresh_rate_and_tearing", "d3d12_max_frame_latency",
      "ac6_widescreen_cinematics", "present_letterbox", "ac6_texture_swaps_enabled",
      "ac6_texture_swaps_replace_enabled", "ac6_effect_mode_fix", "present_dither",
      "ac6_fix_scaling", "ac6_fix_deswizzle", "ac6_fix_dof", "ac6_fix_water_line",
      "ac6_fix_trails", "ac6_fix_flare_flicker", "ac6_flare_drop_quad2", "ac6_frame_handoff_order", "ac6_crash_guards",
      "ac6_quick_slots_max", "ac6_pad_trigger_deadzone", "ac6_kbm_padless",
      "ac6_pad_quit_combo", "ac6_escape_quits", "ac6_cursor_hide_seconds"};
  return it.cvar && names.count(it.cvar);
}
bool g_show_advanced = false;

void Restart() {
#if defined(_WIN32)
  wchar_t exe[MAX_PATH];
  GetModuleFileNameW(nullptr, exe, MAX_PATH);
  std::wstring cmd = GetCommandLineW();
  STARTUPINFOW si{};
  si.cb = sizeof(si);
  PROCESS_INFORMATION pi{};
  if (CreateProcessW(exe, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    REXLOG_WARN("AC6 menú: reiniciando el juego");
    ac6::media::Shutdown();
    ac6::session::Finish("reinicio desde el menú");
    TerminateProcess(GetCurrentProcess(), 0);
  } else {
    REXLOG_ERROR("AC6 menú: no se pudo reiniciar ({})", GetLastError());
  }
#endif
}

// ---------------------------------------------------------------- estilo

float g_s = 1.0f;  // escala de la interfaz (1 = 1080p)

// Colores de los menús del juego: crema sobre azul marino (medidos en sus capturas).
const ImVec4 kAccent(0.886f, 0.902f, 0.871f, 1.00f);  // texto elegido (226,230,222)
const ImVec4 kAmber(1.00f, 0.76f, 0.30f, 1.00f);
const ImVec4 kText(0.784f, 0.800f, 0.745f, 1.00f);     // crema (200,204,190)
const ImVec4 kTextDim(0.560f, 0.590f, 0.690f, 1.00f);  // gris azulado, aún legible
const ImVec4 kWindowBg(0.030f, 0.030f, 0.110f, 0.92f);
const ImVec4 kSidebarBg(0.040f, 0.050f, 0.170f, 0.60f);
const ImVec4 kCard(0.040f, 0.060f, 0.200f, 0.55f);
const ImVec4 kCardHover(0.070f, 0.100f, 0.300f, 0.55f);
const ImVec4 kCardFocus(0.886f, 0.902f, 0.871f, 0.10f);

ImU32 Col(const ImVec4& c, float alpha = 1.0f) {
  return ImGui::GetColorU32(ImVec4(c.x, c.y, c.z, c.w * alpha));
}

float FontBase() { return 21.0f * g_s; }

// Texto con espaciado entre letras, como los rótulos del juego.
float TrackedWidth(ImFont* font, float size, const char* text, float tracking) {
  float w = 0;
  int n = 0;
  for (const char* p = text; *p;) {
    unsigned int c = 0;
    const int len = ImTextCharFromUtf8(&c, p, nullptr);
    if (len <= 0) break;
    w += font->CalcTextSizeA(size, FLT_MAX, 0.0f, p, p + len).x;
    p += len;
    ++n;
  }
  return w + tracking * std::max(0, n - 1);
}
void TrackedText(ImDrawList* dl, ImFont* font, float size, ImVec2 pos, ImU32 col, const char* text, float tracking,
                 bool shadow = true) {
  for (const char* p = text; *p;) {
    unsigned int c = 0;
    const int len = ImTextCharFromUtf8(&c, p, nullptr);
    if (len <= 0) break;
    if (shadow) dl->AddText(font, size, ImVec2(pos.x + size * 0.07f, pos.y + size * 0.07f), IM_COL32(0, 0, 0, 150), p, p + len);
    dl->AddText(font, size, pos, col, p, p + len);
    pos.x += font->CalcTextSizeA(size, FLT_MAX, 0.0f, p, p + len).x + tracking;
    p += len;
  }
}
std::string Upper(const char* text) {
  std::string out;
  for (const char* p = text; *p;) {
    unsigned int c = 0;
    const int len = ImTextCharFromUtf8(&c, p, nullptr);
    if (len <= 0) break;
    if (c >= 'a' && c <= 'z') c -= 32;
    else if (c >= 0xE0 && c <= 0xFE && c != 0xF7) c -= 32;  // á é í ó ú ñ ü...
    char buf[5] = {};
    ImTextCharToUtf8(buf, c);
    out += buf;
    p += len;
  }
  return out;
}
// Casilla con aspa de las listas del juego; llena si está elegida.
void ListBox(ImDrawList* dl, ImVec2 a, float size, bool selected, float alpha = 1.0f) {
  const ImVec2 b(a.x + size, a.y + size);
  const float t = std::max(1.0f, size * 0.045f);
  if (selected) {
    dl->AddRectFilled(a, b, Col(kAccent, alpha));
    dl->AddLine(ImVec2(a.x + t, a.y + t), ImVec2(b.x - t, b.y - t), IM_COL32(40, 44, 70, int(255 * alpha)), t);
    dl->AddLine(ImVec2(b.x - t, a.y + t), ImVec2(a.x + t, b.y - t), IM_COL32(40, 44, 70, int(255 * alpha)), t);
  } else {
    const ImU32 c = Col(kTextDim, 0.55f * alpha);
    dl->AddRect(a, b, c, 0, 0, t);
    dl->AddLine(a, b, c, t * 0.8f);
    dl->AddLine(ImVec2(b.x, a.y), ImVec2(a.x, b.y), c, t * 0.8f);
  }
}

struct FontScope {
  explicit FontScope(float size) { ImGui::PushFont(g_font, size); }
  ~FontScope() { ImGui::PopFont(); }
};

// Pastilla de texto pequeña (marcas «reinicio», etc.).
void Badge(const char* text, const ImVec4& color, bool filled) {
  FontScope f(14.0f * g_s);
  const ImVec2 ts = ImGui::CalcTextSize(text);
  const ImVec2 pad(7 * g_s, 2 * g_s);
  const ImVec2 p = ImGui::GetCursorScreenPos();
  const ImVec2 q(p.x + ts.x + pad.x * 2, p.y + ts.y + pad.y * 2);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  if (filled) dl->AddRectFilled(p, q, Col(color, 0.22f));
  dl->AddRect(p, q, Col(color, filled ? 0.9f : 0.45f));
  dl->AddText(ImVec2(p.x + pad.x, p.y + pad.y), Col(color, filled ? 1.0f : 0.75f), text);
  ImGui::Dummy(ImVec2(q.x - p.x, q.y - p.y));
}

// Interruptor de encendido. Devuelve true al cambiarlo.
bool Toggle(const char* id, bool* v) {
  const float h = ImGui::GetFrameHeight();
  const float w = h * 1.85f;
  const ImVec2 p = ImGui::GetCursorScreenPos();
  const bool pressed = ImGui::InvisibleButton(id, ImVec2(w, h));
  if (pressed) *v = !*v;
  ImGuiStorage* st = ImGui::GetStateStorage();
  const ImGuiID key = ImGui::GetItemID();
  const float target = *v ? 1.0f : 0.0f;
  float t = st->GetFloat(key, target);
  t += (target - t) * std::min(1.0f, ImGui::GetIO().DeltaTime * 16.0f);
  st->SetFloat(key, t);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ImVec4 off(0.10f, 0.14f, 0.34f, 1.0f);
  const ImVec4 bg(off.x + (kAccent.x - off.x) * t, off.y + (kAccent.y - off.y) * t,
                  off.z + (kAccent.z - off.z) * t, 1.0f);
  dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), Col(bg, (ImGui::IsItemHovered() ? 0.55f : 0.40f) + 0.4f * t));
  dl->AddRect(p, ImVec2(p.x + w, p.y + h), Col(kText, 0.45f));
  const float k = h - 8.0f * g_s;
  const ImVec2 kp(p.x + 4 * g_s + (w - h) * t, p.y + 4 * g_s);
  dl->AddRectFilled(kp, ImVec2(kp.x + k, kp.y + k), t > 0.5f ? IM_COL32(24, 28, 70, 255) : Col(kText));
  return pressed;
}

// ---------------------------------------------------------------- dibujo

bool g_reset_pressed = false;  // Y o Supr en este cuadro
const char* g_desc = nullptr;   // descripción del ajuste elegido o señalado (abajo a la izquierda)
bool g_desc_focused = false;
std::vector<const char*> g_labels;

void DrawItem(const Item& it) {
  ImGui::PushID(it.label.es);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  dl->ChannelsSplit(2);
  dl->ChannelsSetCurrent(1);

  const ImVec2 p0 = ImGui::GetCursorScreenPos();
  const float avail = ImGui::GetContentRegionAvail().x;
  const float pad = 9.0f * g_s;
  const float box = 24.0f * g_s;
  const float ctrl_w = std::min(400.0f * g_s, avail * 0.42f);

  // Texto: casilla, nombre y marcas (la ayuda se ve abajo, como en el juego).
  // Nombre centrado con la altura del control.
  const float label_y = std::max(0.0f, (ImGui::GetFrameHeight() - 22.5f * g_s * 1.05f) * 0.5f);
  ImGui::SetCursorScreenPos(ImVec2(p0.x + pad * 2 + box, p0.y + pad + label_y));
  ImGui::BeginGroup();
  {
    FontScope f(22.5f * g_s);
    ImGui::PushStyleColor(ImGuiCol_Text, kText);
    ImGui::TextUnformatted(L(it.label));
    ImGui::PopStyleColor();
  }
  const bool pending = PendingRestart(it);
  if (it.restart) {
    ImGui::SameLine(0, 10 * g_s);
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 3 * g_s);
    if (pending)
      Badge(L("pendiente de reinicio", "restart pending"), kAmber, true);
    else
      Badge(L("reinicio", "restart"), kTextDim, false);
  }
  const char* help = L(it.help);
  ImGui::EndGroup();
  const float left_h = ImGui::GetItemRectMax().y - (p0.y + pad) + label_y;

  // Control, alineado a la derecha y centrado en vertical.
  const float ch = ImGui::GetFrameHeight();
  const float cy = p0.y + pad + std::max(0.0f, (left_h - ch) * 0.5f);
  const float cx = p0.x + avail - pad - ctrl_w;
  ImGui::SetCursorScreenPos(ImVec2(cx, cy));
  bool focused = false;
  switch (it.kind) {
    case Kind::kBool: {
      bool val = GetBool(it.cvar);
      const char* state = val ? L("Activado", "On") : L("Desactivado", "Off");
      const float tw = ImGui::CalcTextSize(state).x;
      const float sw = ch * 1.85f;
      ImGui::SetCursorScreenPos(ImVec2(cx + ctrl_w - sw - tw - 12 * g_s,
                                       cy + (ch - ImGui::GetTextLineHeight()) * 0.5f));
      ImGui::TextColored(val ? kAccent : kTextDim, "%s", state);
      ImGui::SetCursorScreenPos(ImVec2(cx + ctrl_w - sw, cy));
      if (Toggle("##v", &val)) {
        Set(it.cvar, val ? "true" : "false");
        Save();
      }
      focused |= ImGui::IsItemFocused();
      break;
    }
    case Kind::kInt: {
      int val = int(GetNum(it.cvar));
      ImGui::SetNextItemWidth(ctrl_w);
      if (ImGui::SliderInt("##v", &val, int(it.min), int(it.max), it.fmt,
                           ImGuiSliderFlags_AlwaysClamp))
        Set(it.cvar, std::to_string(val));
      if (ImGui::IsItemDeactivatedAfterEdit()) Save();
      focused |= ImGui::IsItemFocused();
      break;
    }
    case Kind::kDouble: {
      float val = float(GetNum(it.cvar));
      ImGui::SetNextItemWidth(ctrl_w);
      if (ImGui::SliderFloat("##v", &val, float(it.min), float(it.max), it.fmt,
                             ImGuiSliderFlags_AlwaysClamp))
        Set(it.cvar, std::to_string(val));
      if (ImGui::IsItemDeactivatedAfterEdit()) Save();
      focused |= ImGui::IsItemFocused();
      break;
    }
    case Kind::kChoice:
    case Kind::kLanguage:
    case Kind::kScale: {
      const int sel = Options(it, g_labels);
      const int count = int(g_labels.size());
      const std::string cur = it.cvar && *it.cvar ? Get(it.cvar) : std::string();
      const char* preview = sel >= 0 ? g_labels[sel]
                            : it.kind == Kind::kScale ? L("Personalizada", "Custom")
                                                      : cur.c_str();
      ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(4 * g_s, 4 * g_s));
      if (ImGui::ArrowButton("##l", ImGuiDir_Left))
        ApplyOption(it, sel <= 0 ? count - 1 : sel - 1);
      focused |= ImGui::IsItemFocused();
      ImGui::SameLine();
      ImGui::SetNextItemWidth(ctrl_w - ch * 2 - 8 * g_s);
      if (ImGui::BeginCombo("##v", preview, ImGuiComboFlags_NoArrowButton)) {
        for (int i = 0; i < count; ++i) {
          if (ImGui::Selectable(g_labels[i], i == sel)) ApplyOption(it, i);
          if (i == sel) ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
      }
      focused |= ImGui::IsItemFocused();
      ImGui::SameLine();
      if (ImGui::ArrowButton("##r", ImGuiDir_Right)) ApplyOption(it, (sel + 1) % count);
      focused |= ImGui::IsItemFocused();
      ImGui::PopStyleVar();
      break;
    }
  }

  if (focused && g_reset_pressed) {
    ResetItem(it);
    Save();
  }

  // Fila: franja que se desvanece hacia la derecha al elegirla, casilla con aspa y línea de separación.
  const float h = std::max(left_h, cy - p0.y - pad + ch) + pad * 2;
  const ImVec2 p1(p0.x + avail, p0.y + h);
  const bool hovered = ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(p0, p1);
  dl->ChannelsSetCurrent(0);
  if (focused || hovered) {
    const ImU32 l = Col(kAccent, focused ? 0.16f : 0.08f), r = Col(kAccent, 0.0f);
    dl->AddRectFilledMultiColor(p0, p1, l, r, r, l);
  }
  if (focused) dl->AddRectFilled(p0, ImVec2(p0.x + 3 * g_s, p1.y), Col(kAccent));
  ListBox(dl, ImVec2(p0.x + pad + 2 * g_s, p0.y + (h - box) * 0.5f), box, focused);
  dl->AddLine(ImVec2(p0.x, p1.y), ImVec2(p1.x, p1.y), Col(kTextDim, 0.18f));
  if (Modified(it))
    dl->AddRectFilled(ImVec2(p0.x + avail - 8 * g_s, p0.y + 4 * g_s), ImVec2(p0.x + avail - 3 * g_s, p0.y + 9 * g_s),
                      Col(kAccent, 0.9f));
  dl->ChannelsMerge();
  if (help && *help && (focused || (hovered && !g_desc_focused))) {
    g_desc = help;
    g_desc_focused |= focused;
  }

  ImGui::SetCursorScreenPos(ImVec2(p0.x, p1.y));
  ImGui::Dummy(ImVec2(avail, 2 * g_s));
  ImGui::PopID();
}

void SectionTitle(const char* text) {
  ImGui::Dummy(ImVec2(0, 12 * g_s));
  const float size = 17.0f * g_s;
  const std::string up = Upper(text);
  ImFont* font = ImGui::GetFont();
  const ImVec2 p = ImGui::GetCursorScreenPos();
  ImDrawList* dl = ImGui::GetWindowDrawList();
  dl->AddText(font, size, p, Col(kText, 0.9f), "\xC2\xBB");  // »
  const float x = p.x + 16 * g_s;
  TrackedText(dl, font, size, ImVec2(x, p.y), Col(kText), up.c_str(), 2.5f * g_s);
  const float w = TrackedWidth(font, size, up.c_str(), 2.5f * g_s);
  const float avail = ImGui::GetContentRegionAvail().x;
  dl->AddLine(ImVec2(x + w + 12 * g_s, p.y + size * 0.6f), ImVec2(p.x + avail, p.y + size * 0.6f), Col(kTextDim, 0.25f));
  ImGui::Dummy(ImVec2(avail, size + 6 * g_s));
}

// ---- rendimiento en directo
constexpr int kHistory = 300;
float g_ms[kHistory] = {};
int g_ms_pos = 0;
int g_ms_count = 0;

void RecordFrame(float dt) {
  g_ms[g_ms_pos] = dt * 1000.0f;
  g_ms_pos = (g_ms_pos + 1) % kHistory;
  g_ms_count = std::min(g_ms_count + 1, kHistory);
}

// Las cifras de la tarjeta «Cuadros» de la página Rendimiento: media, 1 % más lento y peor de los últimos cuadros.
struct FrameFigures {
  float avg = 0, p99 = 0, worst = 0;
};
FrameFigures Figures(const float* ms, int count) {
  FrameFigures f;
  if (count <= 0) return f;
  std::vector<float> v(ms, ms + count);
  for (float x : v) f.avg += x, f.worst = std::max(f.worst, x);
  f.avg /= float(count);
  std::sort(v.begin(), v.end());
  f.p99 = v[std::min(v.size() - 1, size_t(v.size() * 0.99f))];
  return f;
}

// Pruebas (ac6_perf_log + ac6_perf_sysmon, 17/12/2026): la página Rendimiento medida sin abrir el menú. Cada 5 s
// escribe en el registro lo mismo que enseñaría (FPS, media, 1 % más lento y peor cuadro de cada imagen mostrada,
// GPU por cuadro y cargas), para medir las misiones y las sesiones largas con los mismos números que ve el jugador.
void RecordTestFigures(float dt) {
  static std::vector<float> s_window;
  static double s_elapsed = 0;
  if (dt <= 0 || dt > 5.0f) return;
  s_window.push_back(dt * 1000.0f);
  s_elapsed += dt;
  if (s_elapsed < 5.0) return;
  const FrameFigures f = Figures(s_window.data(), int(s_window.size()));
  const ac6::sysmon::Snapshot m = ac6::sysmon::Latest();
  REXLOG_ERROR("AC6 menú rendimiento: fps={:.1f} media_ms={:.2f} lento1_ms={:.1f} peor_ms={:.1f} gpu_ms={:.2f} "
               "cpu_juego={:.0f}% nucleo_max={:.0f}% gpu={:.0f}% vram_juego={:.2f}GB ram_juego={:.2f}GB cuadros={}",
               f.avg > 0 ? 1000.0f / f.avg : 0.0f, f.avg, f.p99, f.worst, m.valid ? m.gpu_frame_ms : -1.0f,
               m.valid ? m.cpu_load_game : -1.0f, m.valid ? m.cpu_core_max : -1.0f, m.valid ? m.gpu_load : -1.0f,
               m.valid ? m.vram_game_gb : -1.0, m.valid ? m.ram_game_gb : -1.0, s_window.size());
  s_window.clear();
  s_elapsed = 0;
}

const ImVec4 kGood(0.36f, 0.86f, 0.55f, 1.0f);
const ImVec4 kBad(1.00f, 0.42f, 0.38f, 1.0f);
const ImVec4 kViolet(0.72f, 0.55f, 1.00f, 1.0f);
const ImVec4 kTeal(0.30f, 0.85f, 0.85f, 1.0f);

ImVec4 TempColor(float c) { return c < 0 ? kTextDim : c < 70 ? kGood : c < 85 ? kAmber : kBad; }
ImVec4 LoadColor(float p) { return p < 0 ? kTextDim : p < 85 ? kText : p < 97 ? kAmber : kBad; }

// Tarjeta con fondo redondeado alrededor de lo que se dibuje entre el constructor y el destructor.
struct Card {
  ImDrawList* dl;
  ImVec2 p0;
  float avail, pad;
  explicit Card(const char* title = nullptr, const char* subtitle = nullptr) {
    dl = ImGui::GetWindowDrawList();
    avail = ImGui::GetContentRegionAvail().x;
    pad = 18 * g_s;
    p0 = ImGui::GetCursorScreenPos();
    dl->ChannelsSplit(2);
    dl->ChannelsSetCurrent(1);
    ImGui::SetCursorScreenPos(ImVec2(p0.x + pad, p0.y + pad * 0.8f));
    ImGui::BeginGroup();
    if (title) {
      {
        FontScope f(21.0f * g_s);
        ImGui::TextColored(kText, "%s", title);
      }
      if (subtitle && *subtitle) {
        ImGui::SameLine(0, 12 * g_s);
        FontScope f(17.0f * g_s);
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 3 * g_s);
        ImGui::TextColored(kTextDim, "%s", subtitle);
      }
      ImGui::Dummy(ImVec2(0, 2 * g_s));
    }
  }
  float Inner() const { return avail - pad * 2; }
  ~Card() {
    ImGui::EndGroup();
    const ImVec2 p1(p0.x + avail, ImGui::GetItemRectMax().y + pad * 0.8f);
    dl->ChannelsSetCurrent(0);
    dl->AddRectFilled(p0, p1, Col(kCard));
    dl->AddRect(p0, p1, Col(kText, 0.16f));
    dl->ChannelsMerge();
    ImGui::SetCursorScreenPos(ImVec2(p0.x, p1.y));
    ImGui::Dummy(ImVec2(avail, 10 * g_s));
  }
};

struct Tile {
  const char* label;
  std::string value;
  ImVec4 color;
  std::string sub;
};

// Cuadrícula de datos: valor grande, nombre debajo y un detalle opcional.
void Tiles(const std::vector<Tile>& tiles, int cols, float width) {
  const float gap = 10 * g_s;
  const float w = (width - gap * (cols - 1)) / cols;
  const float h = 96 * g_s;
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ImVec2 o = ImGui::GetCursorScreenPos();
  for (size_t i = 0; i < tiles.size(); ++i) {
    const int r = int(i) / cols, c = int(i) % cols;
    const ImVec2 p(o.x + c * (w + gap), o.y + r * (h + gap));
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), Col(kWindowBg, 0.85f));
    dl->AddRect(p, ImVec2(p.x + w, p.y + h), Col(kText, 0.12f));
    const Tile& t = tiles[i];
    {
      FontScope f(31.0f * g_s);
      ImGui::SetCursorScreenPos(ImVec2(p.x + 14 * g_s, p.y + 9 * g_s));
      ImGui::TextColored(t.color, "%s", t.value.c_str());
    }
    {
      FontScope f(16.5f * g_s);
      ImGui::SetCursorScreenPos(ImVec2(p.x + 14 * g_s, p.y + 50 * g_s));
      ImGui::TextColored(kText, "%s", t.label);
      if (!t.sub.empty()) {
        ImGui::SetCursorScreenPos(ImVec2(p.x + 14 * g_s, p.y + 71 * g_s));
        ImGui::PushClipRect(p, ImVec2(p.x + w - 6 * g_s, p.y + h), true);
        ImGui::TextColored(kTextDim, "%s", t.sub.c_str());
        ImGui::PopClipRect();
      }
    }
  }
  const int rows = (int(tiles.size()) + cols - 1) / cols;
  ImGui::SetCursorScreenPos(o);
  ImGui::Dummy(ImVec2(width, rows * h + (rows - 1) * gap));
}

struct Series {
  const char* name;
  std::vector<float> v;  // < 0: sin dato
  ImVec4 color;
  const char* unit;
};

// Gráfica de líneas con rejilla, escala a la izquierda y leyenda con el último valor.
void Chart(const char* id, const std::vector<Series>& series, float ymin, float ymax, float step, int capacity,
           float width, float height, const float* marks = nullptr, int nmarks = 0) {
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ImVec2 o = ImGui::GetCursorScreenPos();
  const float axis = 52 * g_s;
  const ImVec2 a(o.x + axis, o.y + 6 * g_s), b(o.x + width, o.y + height);
  dl->AddRectFilled(a, b, Col(kWindowBg, 0.9f), 8 * g_s);
  auto y_of = [&](float v) { return b.y - (std::clamp(v, ymin, ymax) - ymin) / (ymax - ymin) * (b.y - a.y); };
  {
    FontScope f(14.5f * g_s);
    for (float v = ymin; v <= ymax + 1e-3f; v += step) {
      const float y = y_of(v);
      dl->AddLine(ImVec2(a.x, y), ImVec2(b.x, y), Col(kTextDim, 0.16f));
      char t[16];
      std::snprintf(t, sizeof(t), "%.0f", v);
      const ImVec2 ts = ImGui::CalcTextSize(t);
      dl->AddText(ImVec2(a.x - ts.x - 8 * g_s, y - ts.y * 0.5f), Col(kTextDim), t);
    }
    for (int i = 0; i < nmarks; ++i) {  // referencias (p. ej. 16,7 ms = 60 FPS)
      const float y = y_of(marks[i]);
      for (float x = a.x; x < b.x; x += 10 * g_s)
        dl->AddLine(ImVec2(x, y), ImVec2(std::min(b.x, x + 5 * g_s), y), Col(kAmber, 0.55f), 1.5f * g_s);
    }
  }
  dl->PushClipRect(a, b, true);
  const float dx = (b.x - a.x) / float(std::max(2, capacity - 1));
  for (const Series& s : series) {
    const int n = int(s.v.size());
    const float x0 = b.x - dx * float(n - 1);
    std::vector<ImVec2> run;
    auto flush = [&] {
      if (run.size() >= 2) dl->AddPolyline(run.data(), int(run.size()), Col(s.color), ImDrawFlags_None, 2.2f * g_s);
      run.clear();
    };
    for (int i = 0; i < n; ++i) {
      if (s.v[i] < 0) {
        flush();
        continue;
      }
      run.emplace_back(x0 + dx * float(i), y_of(s.v[i]));
    }
    flush();
  }
  dl->PopClipRect();
  ImGui::SetCursorScreenPos(ImVec2(a.x, b.y + 8 * g_s));
  ImGui::PushID(id);
  FontScope f(16.5f * g_s);
  bool first = true;
  for (const Series& s : series) {
    if (!first) ImGui::SameLine(0, 26 * g_s);
    first = false;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float sz = ImGui::GetFontSize() * 0.62f;
    dl->AddRectFilled(ImVec2(p.x, p.y + (ImGui::GetFontSize() - sz) * 0.5f),
                      ImVec2(p.x + sz, p.y + (ImGui::GetFontSize() + sz) * 0.5f), Col(s.color), 3 * g_s);
    ImGui::Dummy(ImVec2(sz + 4 * g_s, ImGui::GetFontSize()));
    ImGui::SameLine(0, 4 * g_s);
    const float last = s.v.empty() ? -1 : s.v.back();
    if (last >= 0)
      ImGui::Text("%s  %.0f%s", s.name, last, s.unit);
    else
      ImGui::TextColored(kTextDim, "%s  %s", s.name, L("no disponible", "not available"));
  }
  ImGui::PopID();
}

std::string Fmt(const char* f, double v) {
  char b[64];
  std::snprintf(b, sizeof(b), f, v);
  return b;
}

std::string Fmt2(const char* f, double a, double b) {
  char t[96];
  std::snprintf(t, sizeof(t), f, a, b);
  return t;
}

void DrawPerformance() {
  float avg = 0, worst = 0, p99 = 0;
  std::vector<float> frames;
  if (g_ms_count) {
    std::vector<float> v;
    v.reserve(g_ms_count);
    for (int i = 0; i < g_ms_count; ++i) {
      const float x = g_ms[(g_ms_pos - g_ms_count + i + kHistory) % kHistory];
      frames.push_back(x);
      v.push_back(x);
      avg += x;
      worst = std::max(worst, x);
    }
    avg /= float(v.size());
    std::sort(v.begin(), v.end());
    p99 = v[std::min(v.size() - 1, size_t(v.size() * 0.99f))];
  }
  const ac6::sysmon::Snapshot s = ac6::sysmon::Latest();
  const ac6::sysmon::History h = ac6::sysmon::GetHistory();
  const char* na = L("no disponible", "not available");
  auto val = [&](float v, const char* f) { return v < 0 ? std::string("-") : Fmt(f, v); };

  // ---- cuadros
  {
    Card card(L("Cuadros", "Frames"), L("últimos 300 cuadros con el menú abierto", "last 300 frames with the menu open"));
    const float fps = avg > 0 ? 1000.0f / avg : 0.0f;
    Tiles({{"FPS", Fmt("%.0f", fps), kAccent, Fmt(L("%.1f ms de media", "%.1f ms average"), avg)},
           {L("1 % más lento", "1% low"), Fmt("%.1f ms", p99), p99 > 33.4f ? kAmber : kText,
            Fmt(L("= %.0f FPS", "= %.0f FPS"), p99 > 0 ? 1000.0 / p99 : 0.0)},
           {L("Peor cuadro", "Worst frame"), Fmt("%.1f ms", worst), worst > 50 ? kBad : worst > 33.4f ? kAmber : kText, ""},
           {L("GPU por cuadro", "GPU per frame"), val(s.gpu_frame_ms, "%.2f ms"), kTeal,
            L("tiempo de dibujo de la escena", "scene render time")}},
          4, card.Inner());
    ImGui::Dummy(ImVec2(0, 6 * g_s));
    const float top = std::max(40.0f, std::ceil(worst * 1.15f / 10.0f) * 10.0f);
    const float marks[] = {16.7f, 33.3f};
    Chart("ms", {{L("Tiempo de cuadro", "Frame time"), frames, kAccent, " ms"}}, 0, top, top > 80 ? 20.0f : 10.0f,
          kHistory, card.Inner(), 150 * g_s, marks, 2);
  }

  // ---- GPU
  {
    const std::string name = s.gpu_name.empty() ? std::string(L("Tarjeta gráfica", "Graphics card")) : s.gpu_name;
    Card card("GPU", name.c_str());
    std::string vram = "-", vram_sub;
    if (s.vram_used_gb >= 0 && s.vram_total_gb > 0) {
      vram = Fmt2("%.1f / %.0f GB", s.vram_used_gb, s.vram_total_gb);
      vram_sub = Fmt(L("el juego: %.2f GB", "the game: %.2f GB"), s.vram_game_gb);
    }
    Tiles({{L("Carga", "Load"), val(s.gpu_load, "%.0f %%"), LoadColor(s.gpu_load),
            s.gpu_load_game >= 0 ? Fmt(L("el juego: %.0f %%", "the game: %.0f %%"), s.gpu_load_game) : ""},
           {L("Temperatura", "Temperature"), val(s.gpu_temp, "%.0f °C"), TempColor(s.gpu_temp), s.gpu_temp < 0 ? na : ""},
           {L("Reloj", "Clock"), val(s.gpu_mhz, "%.0f MHz"), kText,
            s.gpu_mhz_max > 0 ? Fmt(L("máximo %.0f MHz", "max %.0f MHz"), s.gpu_mhz_max) : (s.gpu_mhz < 0 ? na : "")},
           {L("Memoria de vídeo", "Video memory"), vram, kText, vram_sub},
           {L("Consumo", "Power"), val(s.gpu_power, "%.0f %%"), kText,
            s.gpu_power >= 0 ? L("del máximo de la tarjeta", "of the card's limit") : na},
           {L("Ventilador", "Fan"), s.gpu_fan_rpm >= 0 ? Fmt("%.0f RPM", s.gpu_fan_rpm) : "-", kText,
            s.gpu_fan_rpm < 0 ? L("parado o no disponible", "stopped or not available") : ""},
           {L("Reloj de la memoria", "Memory clock"), val(s.gpu_mem_mhz, "%.0f MHz"), kText, s.gpu_mem_mhz < 0 ? na : ""},
           {L("Juego en la GPU", "Game on the GPU"), val(s.gpu_load_game, "%.0f %%"), kText,
            L("motor más usado por el juego", "busiest engine for the game")}},
          4, card.Inner());
  }

  // ---- CPU y memoria
  {
    const std::string sub = s.cpu_name.empty() ? std::string()
                                               : s.cpu_name + Fmt(L("  ·  %.0f hilos", "  ·  %.0f threads"), s.cpu_threads);
    Card card(L("CPU y memoria", "CPU and memory"), sub.c_str());
    std::string ram = "-", ram_sub;
    if (s.ram_total_gb > 0) {
      ram = Fmt2("%.1f / %.0f GB", s.ram_used_gb, s.ram_total_gb);
      ram_sub = Fmt(L("%.0f %% en uso", "%.0f %% in use"), 100.0 * s.ram_used_gb / s.ram_total_gb);
    }
    Tiles({{L("Carga", "Load"), val(s.cpu_load, "%.0f %%"), LoadColor(s.cpu_load),
            s.cpu_load_game >= 0 ? Fmt(L("el juego: %.0f %%", "the game: %.0f %%"), s.cpu_load_game) : ""},
           {L("Núcleo más cargado", "Busiest core"), val(s.cpu_core_max, "%.0f %%"), LoadColor(s.cpu_core_max),
            L("si llega a 100 %, limita los FPS", "at 100% it limits the FPS")},
           {L("Frecuencia", "Clock"), s.cpu_mhz > 0 ? Fmt("%.2f GHz", s.cpu_mhz / 1000.0) : "-", kText,
            s.cpu_mhz > 0 ? L("media de todos los núcleos", "average of all cores") : na},
           {L("Temperatura", "Temperature"), val(s.cpu_temp, "%.0f °C"), TempColor(s.cpu_temp),
            s.cpu_temp >= 0 ? L("zona térmica de la placa (ACPI)", "board thermal zone (ACPI)")
                            : L("Windows no la da sin un controlador", "Windows doesn't expose it without a driver")},
           {L("RAM del sistema", "System RAM"), ram, kText, ram_sub},
           {L("RAM del juego", "Game RAM"), s.ram_game_gb >= 0 ? Fmt("%.2f GB", s.ram_game_gb) : "-", kText,
            s.ram_game_ws_gb >= 0 ? Fmt(L("en memoria física: %.2f GB", "in physical memory: %.2f GB"), s.ram_game_ws_gb) : ""}},
          3, card.Inner());
  }

  // ---- historial
  {
    Card card(L("Historial", "History"), L("últimos 60 s, una muestra cada medio segundo", "last 60 s, one sample every half second"));
    {
      FontScope f(17.0f * g_s);
      ImGui::TextColored(kTextDim, "%s", L("Carga y memoria (%)", "Load and memory (%)"));
    }
    Chart("carga",
          {{"GPU", h.gpu_load, kAccent, " %"}, {"CPU", h.cpu_load, kGood, " %"},
           {L("RAM", "RAM"), h.ram_pct, kViolet, " %"}, {L("VRAM", "VRAM"), h.vram_pct, kTeal, " %"}},
          0, 100, 25, ac6::sysmon::kHistory, card.Inner(), 150 * g_s);
    ImGui::Dummy(ImVec2(0, 8 * g_s));
    {
      FontScope f(17.0f * g_s);
      ImGui::TextColored(kTextDim, "%s", L("Temperatura (°C)", "Temperature (°C)"));
    }
    Chart("temp", {{"GPU", h.gpu_temp, kAmber, " °C"}, {"CPU", h.cpu_temp, kBad, " °C"}}, 20, 100, 20,
          ac6::sysmon::kHistory, card.Inner(), 130 * g_s);
  }
  if (!s.valid) {
    FontScope f(16.5f * g_s);
    ImGui::TextColored(kTextDim, "%s", L("Midiendo…", "Measuring…"));
  }
}

int g_reset_target = -2;  // -2 nada, -1 todo, >= 0 una página
bool g_quit_confirm = false;       // pregunta «¿Salir del juego?» abierta

void ResetPage(int page) {
  for (const Item& it : Items())
    if (page < 0 || it.page == page) ResetItem(it);
  Save();
}

void DrawSystem() {
  const float avail = ImGui::GetContentRegionAvail().x;
  SectionTitle(L("JUEGO", "GAME"));
  const float third = (avail - 20 * g_s) / 3.0f;
  if (ImGui::Button(L("Volver al juego", "Back to the game"), ImVec2(third, 0))) g_visible.store(false);
  ImGui::SameLine(0, 10 * g_s);
  if (ImGui::Button(L("Reiniciar el juego", "Restart the game"), ImVec2(third, 0)))
    Restart();
  ImGui::SameLine(0, 10 * g_s);
  if (ImGui::Button(L("Salir del juego", "Quit game"), ImVec2(third, 0))) g_quit_confirm = true;
  ImGui::TextColored(kTextDim, "%s",
                     L("Aplica los ajustes marcados «reinicio». Guarda antes la partida.",
                       "Applies settings marked \"restart\". Save your game first."));
  SectionTitle(L("AJUSTES", "SETTINGS"));
  if (ImGui::Button(L("Restablecer todos los ajustes del menú", "Reset all menu settings"),
                    ImVec2(avail * 0.5f, 0)))
    g_reset_target = -1;
  int modified = 0;
  for (const Item& it : Items()) modified += Modified(it) ? 1 : 0;
  ImGui::TextColored(kTextDim, L("Ajustes cambiados: %d. Archivo: %s", "Changed settings: %d. File: %s"),
                     modified, g_config_path.string().c_str());
  SectionTitle(L("ATAJOS", "SHORTCUTS"));
  const Tr keys[][2] = {
      {{"F4 · LS + RS", "F4 · LS + RS"}, {"Abrir y cerrar este menú", "Open and close this menu"}},
      {{"LB / RB", "LB / RB"}, {"Sección anterior / siguiente", "Previous / next section"}},
      {{"A · Intro", "A · Enter"}, {"Elegir", "Select"}},
      {{"Y · Supr", "Y · Delete"}, {"Valor por defecto del ajuste", "Reset the setting to default"}},
      {{"B · Esc", "B · Esc"}, {"Volver / cerrar", "Back / close"}},
      {{"F6", "F6"}, {"Lista técnica de todas las opciones", "Technical list of all options"}},
      {{"F11", "F11"}, {"Pantalla completa", "Fullscreen"}},
      {{"Fin · BACK mantenido 3 s", "End · hold BACK 3 s"},
       {"Cerrar el juego", "Quit the game"}},
  };
  if (ImGui::BeginTable("##keys", 2, ImGuiTableFlags_SizingStretchProp)) {
    for (const auto& k : keys) {
      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      ImGui::TextColored(kAccent, "%s", L(k[0]));
      ImGui::TableSetColumnIndex(1);
      ImGui::TextUnformatted(L(k[1]));
    }
    ImGui::EndTable();
  }
}

void DrawPresets() {
  SectionTitle(L("PERFIL GRÁFICO", "GRAPHICS PRESET"));
  const float avail = ImGui::GetContentRegionAvail().x;
  const int n = int(std::size(kPresets));
  const float sp = 8 * g_s;
  const float w = (avail - sp * (n - 1)) / n;
  const char* help = nullptr;
  for (int p = 0; p < n; ++p) {
    if (p) ImGui::SameLine(0, sp);
    ImGui::PushID(p);
    const bool active = PresetActive(kPresets[p]);
    static const char* const kIds[] = {"consola", "rendimiento", "equilibrado", "calidad", "ultra"};
    const bool measured = REXCVAR_GET(ac6_pc_profile) == kIds[p];
    const std::string label = std::string(L(kPresets[p].name)) + (measured ? L(" · tu PC", " · your PC") : "") +
                              "\n" + L(kPresets[p].desc);
    if (active) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(kAccent.x, kAccent.y, kAccent.z, 0.38f));
    {
      FontScope f(16.5f * g_s);
      if (ImGui::Button(label.c_str(), ImVec2(w, 64 * g_s))) ApplyPreset(p);
    }
    if (active) ImGui::PopStyleColor();
    if (ImGui::IsItemHovered() || ImGui::IsItemFocused() || (active && !help)) help = L(kPresets[p].help);
    ImGui::PopID();
  }
  if (!help)
    help = L("Personalizado. Elige un perfil para ajustar de una vez la resolución, el escalado y el detalle.",
             "Custom. Pick a preset to set resolution, upscaling and detail at once.");
  FontScope f(16.5f * g_s);
  ImGui::TextColored(kTextDim, "%s", help);
  if (!REXCVAR_GET(ac6_pc_profile).empty() && !REXCVAR_GET(ac6_pc_profile_note).empty())
    ImGui::TextColored(kTextDim, "%s %s", L("«Tu PC»: medido al compilar.", "\"Your PC\": measured when building."),
                       REXCVAR_GET(ac6_pc_profile_note).c_str());
}

void FeedGamepad(ImGuiIO& io) {
  static uint32_t seen = 0;
  static uint16_t prev = 0;
  const uint32_t seq = g_pad_seq.load(std::memory_order_acquire);
  if (seq == seen) return;
  seen = seq;
  const uint16_t b = g_pad_buttons.load(std::memory_order_relaxed);
  const struct {
    uint16_t bit;
    ImGuiKey key;
  } map[] = {{kDpadUp, ImGuiKey_GamepadDpadUp},     {kDpadDown, ImGuiKey_GamepadDpadDown},
             {kDpadLeft, ImGuiKey_GamepadDpadLeft}, {kDpadRight, ImGuiKey_GamepadDpadRight},
             {kA, ImGuiKey_GamepadFaceDown},        {kB, ImGuiKey_GamepadFaceRight},
             {kX, ImGuiKey_GamepadFaceLeft},        {kY, ImGuiKey_GamepadFaceUp},
             {kStart, ImGuiKey_GamepadStart}};
  for (const auto& m : map)
    if ((b ^ prev) & m.bit) io.AddKeyEvent(m.key, (b & m.bit) != 0);
  const float lx = float(g_pad_lx.load()) / 32767.0f, ly = float(g_pad_ly.load()) / 32767.0f;
  auto axis = [&](ImGuiKey key, float v) {
    io.AddKeyAnalogEvent(key, v > 0.35f, v > 0.35f ? std::min(1.0f, v) : 0.0f);
  };
  axis(ImGuiKey_GamepadLStickLeft, -lx);
  axis(ImGuiKey_GamepadLStickRight, lx);
  axis(ImGuiKey_GamepadLStickUp, ly);
  axis(ImGuiKey_GamepadLStickDown, -ly);
  prev = b;
}

uint16_t g_last_buttons_drawn = 0;
int g_page = 0;
int g_page_shown = -1;

struct StyleScope {
  int colors = 0, vars = 0;
  void C(ImGuiCol idx, const ImVec4& c) {
    ImGui::PushStyleColor(idx, c);
    ++colors;
  }
  void V(ImGuiStyleVar idx, float v) {
    ImGui::PushStyleVar(idx, v);
    ++vars;
  }
  void V(ImGuiStyleVar idx, const ImVec2& v) {
    ImGui::PushStyleVar(idx, v);
    ++vars;
  }
  ~StyleScope() {
    ImGui::PopStyleColor(colors);
    ImGui::PopStyleVar(vars);
  }
};

}  // namespace

// ---------------------------------------------------------------- API

void SetupFonts(ImFontAtlas* atlas) {
#if defined(_WIN32)
  static const ImWchar ranges[] = {0x0020, 0x00FF, 0x2010, 0x2027, 0x3000, 0x30FF,
                                   0x4E00, 0x9FAF, 0};
  const char* candidates[] = {"C:\\Windows\\Fonts\\bahnschrift.ttf", "C:\\Windows\\Fonts\\segoeui.ttf",
                              "C:\\Windows\\Fonts\\arial.ttf"};
  for (const char* path : candidates) {
    if (!std::filesystem::exists(path)) continue;
    ImFontConfig cfg;
    cfg.OversampleH = 2;
    cfg.OversampleV = 2;
    g_font = atlas->AddFontFromFileTTF(path, 22.0f, &cfg, ranges);
    if (g_font) break;
  }
  // Japonés del nombre del idioma (si está la fuente).
  if (g_font && std::filesystem::exists("C:\\Windows\\Fonts\\YuGothM.ttc")) {
    ImFontConfig cfg;
    cfg.MergeMode = true;
    atlas->AddFontFromFileTTF("C:\\Windows\\Fonts\\YuGothM.ttc", 22.0f, &cfg, ranges);
  }
  g_hint_font = g_font;
#endif
}

void OnPadPoll(uint8_t* s) {
  ac6::credits::Poll();
  static uint16_t prev = 0;
  const uint16_t b = rex::memory::load_and_swap<uint16_t>(s + 4);
  const bool combo = (b & (kLThumb | kRThumb)) == (kLThumb | kRThumb);
  const bool prev_combo = (prev & (kLThumb | kRThumb)) == (kLThumb | kRThumb);
  prev = b;
  // BACK (Select) mantenido 3 s: cerrar el juego. El juego sigue viendo BACK (pulsación normal).
  const bool quit_combo = (b & kBack) != 0 && !g_visible.load();
  {
    static std::chrono::steady_clock::time_point since;
    static bool held = false;
    if (quit_combo && REXCVAR_GET(ac6_pad_quit_combo)) {
      const auto now = std::chrono::steady_clock::now();
      if (!held) since = now;
      held = true;
      if (now - since >= std::chrono::milliseconds(3000)) QuitGame("BACK mantenido 3 s");
    } else {
      held = false;
    }
  }
  if (combo && !prev_combo) {
    g_visible.store(!g_visible.load());
    g_swallow_until_release.store(true);
  }
  const bool open = g_visible.load();
  if (open) {
    g_pad_buttons.store(b, std::memory_order_relaxed);
    g_pad_lx.store(int16_t(rex::memory::load_and_swap<uint16_t>(s + 8)));
    g_pad_ly.store(int16_t(rex::memory::load_and_swap<uint16_t>(s + 10)));
    g_pad_seq.fetch_add(1, std::memory_order_release);
  }
  if (!open && g_swallow_until_release.load() && b == 0) g_swallow_until_release.store(false);
  if (open || g_swallow_until_release.load() || combo) {
    std::memset(s + 4, 0, 12);  // botones, gatillos y sticks en reposo para el juego
  }
}

bool MenuInEnglish() { return ReadMenuInEnglish(); }
ImFont* MenuFont() { return g_font; }

void SaveSettings() { Save(); }

SettingsMenu::SettingsMenu(rex::ui::ImGuiDrawer* drawer, std::filesystem::path config_path)
    : ImGuiDialog(drawer) {
  g_config_path = std::move(config_path);
  StampConfig(g_config_time, g_config_size);
  WatchConfig();
  for (const Item& it : Items())
    for (const char* c : CvarsOf(it)) g_initial[c] = Get(c);
  // La lista técnica del SDK deja F4 al menú.
  rex::cvar::SetSessionDefault("bind_settings", "F6");
  rex::ui::RegisterBind("bind_ac6_menu", "F4", "Menú de ajustes de AC6",
                        [] { g_visible.store(!g_visible.load()); });
  // ESC: cierre normal de la ventana (guarda y apaga como el botón de cerrar). Con teclado y
  // ratón ESC es la pausa.
  rex::ui::RegisterBind("bind_ac6_quit", "Escape", "Cerrar el juego", [] {
    if (!REXCVAR_GET(ac6_escape_quits) || g_visible.load() || REXCVAR_GET(ac6_kbm_enabled))
      return;
    QuitGame("ESC");
  });
  ac6::quick::RegisterBinds();
  ac6::media::RegisterBinds();
}

SettingsMenu::~SettingsMenu() {
  rex::ui::UnregisterBind("bind_ac6_menu");
  rex::ui::UnregisterBind("bind_ac6_quit");
  ac6::quick::UnregisterBinds();
  ac6::media::UnregisterBinds();
}

bool SettingsMenu::IsVisible() const {
  return g_visible.load() || (g_in_game_menu.load(std::memory_order_relaxed) && REXCVAR_GET(ac6_menu_in_game)) ||
         !ac6::quick::Toast().empty() || !ac6::media::Toast().empty() || !ac6::aircraft16::HangarNotice().empty() ||
         ac6::media::RecordingSeconds() >= 0.0;
}

// Aviso del guardado rápido (abajo, centrado, sin quitar el mando ni el teclado al juego).
void DrawQuickToast(ImGuiIO& io) {
  std::string text = ac6::quick::Toast();
  if (text.empty()) text = ac6::media::Toast();
  if (text.empty()) return;
  ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.88f),
                          ImGuiCond_Always, ImVec2(0.5f, 0.5f));
  ImGui::SetNextWindowBgAlpha(0.8f);
  ImGui::Begin("##ac6_quick_toast", nullptr,
               ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                   ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav |
                   ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoSavedSettings);
  ImGui::TextUnformatted(text.c_str());
  ImGui::End();
}

// Paso de WEAPON SELECT del Harrier (dos especiales): arriba, centrado, sin quitar el mando al juego.
void DrawHangarNotice(ImGuiIO& io) {
  const std::string text = ac6::aircraft16::HangarNotice();
  if (text.empty()) return;
  ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.035f), ImGuiCond_Always,
                          ImVec2(0.5f, 0.0f));
  ImGui::SetNextWindowBgAlpha(0.75f);
  ImGui::Begin("##ac6_hangar_notice", nullptr,
               ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoInputs |
                   ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoSavedSettings);
  ImGui::TextUnformatted(text.c_str());
  ImGui::End();
}

// Punto rojo y tiempo mientras se graba (no sale en el video).
void DrawRecording(ImGuiIO& io) {
  const double t = ac6::media::RecordingSeconds();
  if (t < 0.0) return;
  char text[32];
  std::snprintf(text, sizeof(text), "REC %d:%02d", int(t) / 60, int(t) % 60);
  ImDrawList* list = ImGui::GetForegroundDrawList();
  const ImVec2 size = ImGui::CalcTextSize(text);
  const float r = size.y * 0.35f;
  const ImVec2 at(io.DisplaySize.x - size.x - 24.0f, 20.0f);
  list->AddRectFilled(ImVec2(at.x - r * 2 - 18.0f, at.y - 6.0f),
                      ImVec2(at.x + size.x + 10.0f, at.y + size.y + 6.0f), IM_COL32(0, 0, 0, 150), 6.0f);
  if (std::fmod(t, 1.0) < 0.6)
    list->AddCircleFilled(ImVec2(at.x - r - 8.0f, at.y + size.y * 0.5f), r, IM_COL32(230, 40, 40, 255));
  list->AddText(at, IM_COL32(255, 255, 255, 255), text);
}

// Pantallas del juego (vtable de su tarea de modo): el menú principal y la de contenido descargable, a la
// que lleva la entrada «BAZAR XBOX LIVE» (en el port, «OPCIONES DEL PORT»).
constexpr uint32_t kMainMenuScreen = 0x82064E4C;
constexpr uint32_t kDownloadsScreen = 0x82064EFC;

void GameMenuTick(uint8_t* s) {
  const uint32_t now_screen = ac6::CurrentScreenId();
  const bool scripted = ac6::autotest::PadScriptActive();
  // Pantallas de menú del juego (inicio, campaña, informe, hangar...): todas menos las de la misión en
  // marcha (vuelo, cinemáticas del motor y pausa) y las cinemáticas de video.
  const bool front = REXCVAR_GET(ac6_menu_in_game) && now_screen && !ac6::IsGameplayScreen(now_screen) &&
                     !ac6::CinematicPlaying();
  g_in_game_menu.store(front, std::memory_order_relaxed);
  // En vuelo y en cinemáticas del motor (pantalla de la misión en marcha) y en los vídeos, la precarga del disco no
  // lee: el juego lee del disco sin parar (el video y su sonido) y una lectura de la precarga delante es un tirón.
  rex::filesystem::SetDiscPreloadPaused((now_screen && ac6::IsGameplayScreen(now_screen)) || ac6::CinematicPlaying());
  {
    // Pulsación corta de BACK: abre el menú del port. El juego no ve BACK en esas pantallas; mantenerlo 3 s
    // sigue cerrando el juego (OnPadPoll).
    static std::chrono::steady_clock::time_point since;
    static bool held = false, from_menu = false;
    const auto now = std::chrono::steady_clock::now();
    const uint16_t pad = rex::memory::load_and_swap<uint16_t>(s + 4);
    if ((pad & kBack) && !g_visible.load()) {
      if (!held) since = now, from_menu = front;
      held = true;
    } else if (held) {
      if (from_menu && !g_visible.load() && now - since < std::chrono::milliseconds(700)) {
        REXLOG_WARN("AC6 menú: BACK abre el menú del port (pantalla {:08X})", now_screen);
        OpenFromGameMenu();
      }
      held = false;
    }
    if (held && from_menu) rex::memory::store_and_swap<uint16_t>(s + 4, uint16_t(pad & ~kBack));
  }
  // Con el mando de las pruebas el menú no recibe botones (B lo cierra) y el juego no los ve mientras está abierto.
  if (scripted && g_visible.load()) {
    if (rex::memory::load_and_swap<uint16_t>(s + 4) & 0x2000) g_visible.store(false);
    std::memset(s + 4, 0, 12);
  }
  static uint32_t last_screen = 0;
  static bool from_entry = false;  // el menú se abrió desde la entrada del menú principal
  static int press_a = 0;          // cuadros de A para que el juego vuelva al menú principal
  const uint32_t screen = now_screen;
  if (screen && screen != last_screen) {
    REXLOG_WARN("AC6 menú: pantalla {:08X}", screen);
    if (last_screen == kMainMenuScreen && screen == kDownloadsScreen && REXCVAR_GET(ac6_menu_in_game)) {
      REXLOG_WARN("AC6 menú: «Opciones del port» elegido en el menú principal");
      OpenFromGameMenu();
      from_entry = true;
    }
    last_screen = screen;
  }
  const uint16_t b = rex::memory::load_and_swap<uint16_t>(s + 4);
  if (from_entry && !g_visible.load()) {
    from_entry = false;
    press_a = screen == kDownloadsScreen ? 8 : 0;
  }
  if (press_a > 0) {
    --press_a;
    const uint16_t game = press_a >= 4 ? uint16_t((b & ~0x2000) | kA) : uint16_t(b & ~(kA | 0x2000));
    rex::memory::store_and_swap<uint16_t>(s + 4, game);
  }
}

bool OnMainMenuScreen() { return ac6::CurrentScreenId() == kMainMenuScreen; }

void OpenFromGameMenu() {
  g_visible.store(true);
  g_swallow_until_release.store(true);
}

// Iconos de botones del mando con el estilo activo, como los del juego (ver herramientas/glifos).
enum class PadButton { kA, kB, kX, kY, kBack, kLB, kRB };

void DrawPadGlyph(ImDrawList* list, ImVec2 c, float r, PadButton button) {
  const int style = ac6::vk::glyphs::ActiveStyle();
  const ImU32 sombra = IM_COL32(0, 0, 0, 120), blanco = IM_COL32(236, 236, 242, 255);
  ImFont* font = g_font ? g_font : ImGui::GetFont();
  auto centered = [&](const char* t, float size, ImU32 col) {
    const ImVec2 ts = font->CalcTextSizeA(size, FLT_MAX, 0.0f, t);
    list->AddText(font, size, ImVec2(c.x - ts.x * 0.5f, c.y - ts.y * 0.5f), col, t);
  };
  if (button == PadButton::kLB || button == PadButton::kRB) {  // gatillo superior: pastilla con su nombre
    const bool left = button == PadButton::kLB;
    const char* t = style == 2 ? (left ? "L1" : "R1") : style == 3 ? (left ? "L" : "R") : (left ? "LB" : "RB");
    const ImVec2 a(c.x - r * 1.25f, c.y - r * 0.78f), b(c.x + r * 1.25f, c.y + r * 0.78f);
    list->AddRectFilled(ImVec2(a.x, a.y + r * 0.1f), ImVec2(b.x, b.y + r * 0.1f), sombra, r * 0.35f);
    list->AddRectFilled(a, b, IM_COL32(150, 152, 164, 255), r * 0.35f);
    list->AddRectFilled(ImVec2(a.x + r * 0.1f, a.y + r * 0.1f), ImVec2(b.x - r * 0.1f, b.y - r * 0.08f),
                        IM_COL32(28, 28, 34, 255), r * 0.28f);
    centered(t, r * 1.05f, blanco);
    return;
  }
  if (button == PadButton::kBack && style == 0) {  // Xbox 360: pastilla gris con flecha, como la del juego
    const ImVec2 a(c.x - r * 1.0f, c.y - r * 0.74f), b(c.x + r * 1.0f, c.y + r * 0.74f);
    list->AddRectFilled(ImVec2(a.x, a.y + r * 0.12f), ImVec2(b.x, b.y + r * 0.12f), sombra, r * 0.74f);
    list->AddRectFilled(a, b, IM_COL32(150, 152, 158, 255), r * 0.74f);
    list->AddRectFilled(ImVec2(a.x + r * 0.12f, a.y + r * 0.1f), ImVec2(b.x - r * 0.12f, c.y), IM_COL32(215, 217, 222, 255),
                        r * 0.6f);
    list->AddTriangleFilled(ImVec2(c.x - r * 0.46f, c.y), ImVec2(c.x + r * 0.3f, c.y - r * 0.46f),
                            ImVec2(c.x + r * 0.3f, c.y + r * 0.46f), IM_COL32(24, 24, 28, 255));
    return;
  }
  static const char* const kXbox[] = {"A", "B", "X", "Y"};
  const int face = button == PadButton::kA ? 0 : button == PadButton::kB ? 1 : button == PadButton::kX ? 2 : 3;
  if (style == 0 && button != PadButton::kBack) {  // Xbox 360: bola de color con letra oscura
    static const ImU32 kBall[] = {IM_COL32(110, 170, 40, 255), IM_COL32(200, 40, 34, 255), IM_COL32(40, 110, 210, 255),
                                  IM_COL32(230, 180, 20, 255)};
    list->AddCircleFilled(ImVec2(c.x, c.y + r * 0.1f), r * 1.04f, sombra, 40);
    list->AddCircleFilled(c, r, kBall[face], 40);
    list->AddCircleFilled(ImVec2(c.x, c.y - r * 0.32f), r * 0.6f, IM_COL32(255, 255, 255, 50), 40);
    centered(kXbox[face], r * 1.45f, IM_COL32(20, 22, 18, 235));
    return;
  }
  // Botón oscuro con aro claro, brillo arriba y símbolo.
  list->AddCircleFilled(ImVec2(c.x, c.y + r * 0.1f), r * 1.04f, sombra, 40);
  list->AddCircleFilled(c, r, IM_COL32(150, 152, 164, 255), 40);
  list->AddCircleFilled(ImVec2(c.x, c.y + r * 0.04f), r * 0.9f, IM_COL32(28, 28, 34, 255), 40);
  list->AddCircleFilled(ImVec2(c.x, c.y - r * 0.3f), r * 0.58f, IM_COL32(255, 255, 255, 22), 40);
  const float g = std::max(1.5f, r * 0.15f);
  if (button == PadButton::kBack) {
    if (style == 3) {  // Switch: −
      list->AddLine(ImVec2(c.x - r * 0.34f, c.y), ImVec2(c.x + r * 0.34f, c.y), blanco, g * 1.4f);
    } else if (style == 1) {  // Xbox Series: vista (dos ventanas)
      const float a = r * 0.4f;
      list->AddRect(ImVec2(c.x - a * 1.3f, c.y - a * 1.1f), ImVec2(c.x + a * 0.5f, c.y + a * 0.4f), blanco, a * 0.25f, 0, g);
      list->AddRectFilled(ImVec2(c.x - a * 0.5f, c.y - a * 0.4f), ImVec2(c.x + a * 1.3f, c.y + a * 1.1f), blanco, a * 0.25f);
    } else {  // PlayStation: crear (tres rayos sobre un punto)
      const float s = r * 0.58f, y0 = c.y + s * 0.45f;
      list->AddCircleFilled(ImVec2(c.x, y0), g * 0.95f, blanco, 16);
      for (const float t : {-90.0f, -40.0f, -140.0f}) {
        const float x = c.x + s * std::cos(t * 3.14159265f / 180.0f), y = y0 + s * 1.15f * std::sin(t * 3.14159265f / 180.0f);
        list->AddLine(ImVec2(c.x + (x - c.x) * 0.42f, y0 + (y - y0) * 0.42f), ImVec2(x, y), blanco, g);
      }
    }
    return;
  }
  if (style == 1) {  // Xbox Series: letra de color
    static const ImU32 kLetter[] = {IM_COL32(120, 214, 72, 255), IM_COL32(250, 76, 62, 255), IM_COL32(66, 156, 255, 255),
                                    IM_COL32(255, 204, 40, 255)};
    centered(kXbox[face], r * 1.4f, kLetter[face]);
  } else if (style == 3) {  // Switch: letra blanca por posición (abajo B, derecha A, izquierda Y, arriba X)
    static const char* const kSwitch[] = {"B", "A", "Y", "X"};
    centered(kSwitch[face], r * 1.4f, blanco);
  } else {  // PlayStation: cruz, círculo, cuadrado, triángulo
    const float s = r * 0.46f, w = std::max(1.5f, r * 0.2f);
    switch (face) {
      case 0: {
        const ImU32 k = IM_COL32(130, 178, 255, 255);
        list->AddLine(ImVec2(c.x - s, c.y - s), ImVec2(c.x + s, c.y + s), k, w);
        list->AddLine(ImVec2(c.x + s, c.y - s), ImVec2(c.x - s, c.y + s), k, w);
        break;
      }
      case 1: list->AddCircle(c, s, IM_COL32(255, 98, 110, 255), 24, w); break;
      case 2: list->AddRect(ImVec2(c.x - s * 0.9f, c.y - s * 0.9f), ImVec2(c.x + s * 0.9f, c.y + s * 0.9f),
                            IM_COL32(240, 140, 214, 255), 0, 0, w); break;
      default:
        list->AddTriangle(ImVec2(c.x, c.y - s * 1.05f), ImVec2(c.x + s * 1.05f, c.y + s * 0.75f),
                          ImVec2(c.x - s * 1.05f, c.y + s * 0.75f), IM_COL32(60, 224, 186, 255), w);
    }
  }
}

void DrawBackGlyph(ImDrawList* list, ImVec2 c, float r) { DrawPadGlyph(list, c, r, PadButton::kBack); }

// Indicación de botón en los menús del juego, arriba a la derecha (abajo está la barra de botones del juego), con
// el aspecto de las del juego: su icono de BACK, mayúsculas en su color crema y sombra, sin recuadro.
void DrawMenuHint(ImGuiIO& io) {
  if (g_visible.load() || !g_in_game_menu.load(std::memory_order_relaxed) || REXCVAR_GET(ac6_kbm_enabled)) return;
  // Zona 16:9 del juego (con pantallas más anchas, centrada).
  const float area_w = std::min(io.DisplaySize.x, io.DisplaySize.y * 16.0f / 9.0f);
  const float x0 = (io.DisplaySize.x - area_w) * 0.5f;
  const float u = io.DisplaySize.y / 720.0f;  // píxeles por píxel del juego a 720p
  ImDrawList* list = ImGui::GetForegroundDrawList();
  ImFont* font = g_hint_font ? g_hint_font : (g_font ? g_font : ImGui::GetFont());
  const float size = 19.0f * u;
  const char* text = ReadMenuInEnglish() ? "PORT OPTIONS" : "OPCIONES DEL PORT";
  const ImVec2 ts = font->CalcTextSizeA(size, FLT_MAX, 0.0f, text);
  const float r = 13.0f * u, gap = 7.0f * u;
  const float right = x0 + area_w * 0.922f, cy = io.DisplaySize.y * 0.085f;
  const ImVec2 tp(right - ts.x, cy - ts.y * 0.5f);
  DrawBackGlyph(list, ImVec2(tp.x - gap - r, cy), r);
  list->AddText(font, size, ImVec2(tp.x + 1.5f * u, tp.y + 1.5f * u), IM_COL32(0, 0, 0, 170), text);
  list->AddText(font, size, tp, IM_COL32(200, 204, 190, 255), text);
}

void SettingsMenu::OnDraw(ImGuiIO& io) {
  DrawQuickToast(io);
  DrawHangarNotice(io);
  DrawRecording(io);
  DrawMenuHint(io);
  static bool test_open = false;
  if (REXCVAR_GET(ac6_menu_test_open) != test_open) {
    test_open = REXCVAR_GET(ac6_menu_test_open);
    g_visible.store(test_open);
    if (test_open && REXCVAR_GET(ac6_menu_test_page) >= 0 && REXCVAR_GET(ac6_menu_test_page) < kPageCount)
      g_page = REXCVAR_GET(ac6_menu_test_page);
  }
  ac6::sysmon::SetActive((g_visible.load() && g_page == kRendimiento) || ac6::autotest::PerfSysmonActive());
  if (ac6::autotest::PerfSysmonActive()) RecordTestFigures(io.DeltaTime);
  if (!g_visible.load()) {
    g_quit_confirm = false;
    io.ConfigFlags &= ~(ImGuiConfigFlags_NavEnableGamepad | ImGuiConfigFlags_NavEnableKeyboard);
    g_ms_count = 0;
    g_page_shown = -1;
    return;
  }
  io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad | ImGuiConfigFlags_NavEnableKeyboard;
  io.BackendFlags |= ImGuiBackendFlags_HasGamepad;
  FeedGamepad(io);
  RecordFrame(io.DeltaTime);
  g_en = ReadMenuInEnglish();

  // LB / RB cambian de sección; Y reinicia el ajuste elegido; B cierra.
  const uint16_t b = g_pad_buttons.load(std::memory_order_relaxed);
  const uint16_t pressed = b & ~g_last_buttons_drawn;
  g_last_buttons_drawn = b;
  if (pressed & kLB) g_page = (g_page + kPageCount - 1) % kPageCount;
  if (pressed & kRB) g_page = (g_page + 1) % kPageCount;
  const bool popup_open = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId);
  g_reset_pressed = !popup_open && ((pressed & kY) || ImGui::IsKeyPressed(ImGuiKey_Delete, false));
  if (!popup_open && ((pressed & kB) || ImGui::IsKeyPressed(ImGuiKey_Escape, false))) {
    g_visible.store(false);
    return;
  }

  g_s = std::max(0.6f, io.DisplaySize.y / 1080.0f);
  ImGui::PushFont(g_font, FontBase());

  // Con el aspecto de los menús del juego: medidas de sus pantallas a 1280x720, en su zona 16:9.
  const ImVec2 D = io.DisplaySize;
  const float area_w = std::min(D.x, D.y * 16.0f / 9.0f), area_h = area_w * 9.0f / 16.0f;
  const float ox = (D.x - area_w) * 0.5f, oy = (D.y - area_h) * 0.5f, u = area_h / 720.0f;
  const auto P = [&](float x, float y) { return ImVec2(ox + x * u, oy + y * u); };

  // Fondo: degradado azul marino con columnas más oscuras y trama fina, como el del juego.
  {
    ImDrawList* bg = ImGui::GetBackgroundDrawList();
    const ImU32 top = IM_COL32(16, 7, 30, 242), mid = IM_COL32(23, 38, 114, 242), bot = IM_COL32(8, 5, 25, 242);
    const float ym = D.y * 0.42f;
    bg->AddRectFilledMultiColor(ImVec2(0, 0), ImVec2(D.x, ym), top, top, mid, mid);
    bg->AddRectFilledMultiColor(ImVec2(0, ym), D, mid, mid, bot, bot);
    const float bands[][2] = {{127, 182}, {597, 622}, {882, 907}};
    for (const auto& band : bands) {
      bg->AddRectFilled(ImVec2(P(band[0], 0).x, 0), ImVec2(P(band[1], 0).x, D.y), IM_COL32(0, 0, 25, 45));
      bg->AddLine(ImVec2(P(band[0], 0).x, 0), ImVec2(P(band[0], 0).x, D.y), IM_COL32(255, 255, 255, 10));
      bg->AddLine(ImVec2(P(band[1], 0).x, 0), ImVec2(P(band[1], 0).x, D.y), IM_COL32(255, 255, 255, 10));
    }
    for (float y = 0; y < D.y; y += 3.0f * u) bg->AddLine(ImVec2(0, y), ImVec2(D.x, y), IM_COL32(0, 0, 0, 22));
  }

  StyleScope style;
  style.V(ImGuiStyleVar_WindowRounding, 0.0f);
  style.V(ImGuiStyleVar_ChildRounding, 0.0f);
  style.V(ImGuiStyleVar_FrameRounding, 0.0f);
  style.V(ImGuiStyleVar_PopupRounding, 0.0f);
  style.V(ImGuiStyleVar_GrabRounding, 0.0f);
  style.V(ImGuiStyleVar_ScrollbarRounding, 0.0f);
  style.V(ImGuiStyleVar_WindowBorderSize, 0.0f);
  style.V(ImGuiStyleVar_PopupBorderSize, 1.0f);
  style.V(ImGuiStyleVar_FrameBorderSize, 1.0f);
  style.V(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
  style.V(ImGuiStyleVar_ItemSpacing, ImVec2(10 * g_s, 6 * g_s));
  style.V(ImGuiStyleVar_FramePadding, ImVec2(10 * g_s, 7 * g_s));
  style.V(ImGuiStyleVar_GrabMinSize, 14.0f * g_s);
  style.V(ImGuiStyleVar_ScrollbarSize, 6.0f * g_s);
  style.C(ImGuiCol_WindowBg, ImVec4(0, 0, 0, 0));
  style.C(ImGuiCol_ChildBg, ImVec4(0, 0, 0, 0));
  style.C(ImGuiCol_PopupBg, ImVec4(0.03f, 0.05f, 0.17f, 0.98f));
  style.C(ImGuiCol_Border, ImVec4(kText.x, kText.y, kText.z, 0.30f));
  style.C(ImGuiCol_Text, kText);
  style.C(ImGuiCol_TextDisabled, kTextDim);
  style.C(ImGuiCol_FrameBg, ImVec4(0.05f, 0.08f, 0.24f, 0.85f));
  style.C(ImGuiCol_FrameBgHovered, ImVec4(0.10f, 0.15f, 0.38f, 0.90f));
  style.C(ImGuiCol_FrameBgActive, ImVec4(0.14f, 0.20f, 0.48f, 1.0f));
  style.C(ImGuiCol_SliderGrab, kText);
  style.C(ImGuiCol_SliderGrabActive, kAccent);
  style.C(ImGuiCol_Button, ImVec4(0.05f, 0.08f, 0.24f, 0.85f));
  style.C(ImGuiCol_ButtonHovered, ImVec4(0.12f, 0.18f, 0.42f, 0.95f));
  style.C(ImGuiCol_ButtonActive, ImVec4(0.18f, 0.26f, 0.55f, 1.0f));
  style.C(ImGuiCol_Header, ImVec4(kAccent.x, kAccent.y, kAccent.z, 0.14f));
  style.C(ImGuiCol_HeaderHovered, ImVec4(kAccent.x, kAccent.y, kAccent.z, 0.22f));
  style.C(ImGuiCol_HeaderActive, ImVec4(kAccent.x, kAccent.y, kAccent.z, 0.30f));
  style.C(ImGuiCol_NavCursor, kAccent);
  style.C(ImGuiCol_ScrollbarBg, ImVec4(0, 0, 0, 0));
  style.C(ImGuiCol_ScrollbarGrab, ImVec4(kText.x, kText.y, kText.z, 0.35f));
  style.C(ImGuiCol_ModalWindowDimBg, ImVec4(0, 0, 0, 0.55f));

  ImGui::SetNextWindowSize(D, ImGuiCond_Always);
  ImGui::SetNextWindowPos(ImVec2(0, 0), ImGuiCond_Always);
  if (ImGui::Begin("###ac6_menu", nullptr,
                   ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize |
                       ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar |
                       ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBackground |
                       ImGuiWindowFlags_NoBringToFrontOnFocus)) {
    if (ImGui::IsWindowAppearing()) ImGui::SetWindowFocus();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImFont* font = ImGui::GetFont();
    const ImU32 bright = Col(kAccent), cream = Col(kText);
    const ImU32 dim = IM_COL32(110, 116, 152, 255);

    // ---- cabecera: recuadro con icono y ruta («» OPCIONES DEL PORT / »» SECCIÓN)
    {
      const ImVec2 a = P(136, 36), b = P(202, 102);
      dl->AddRectFilled(a, b, IM_COL32(10, 12, 40, 110));
      dl->AddRect(a, b, cream, 0, 0, 1.5f * u);
      // Icono de ajustes: tres guías con su mando.
      const float rows[] = {52, 69, 86}, knobs[] = {160, 180, 166};
      for (int i = 0; i < 3; ++i) {
        dl->AddLine(P(148, rows[i]), P(190, rows[i]), cream, 1.6f * u);
        dl->AddRectFilled(P(knobs[i] - 4, rows[i] - 4), P(knobs[i] + 4, rows[i] + 4), cream);
      }
      const float size = 17.0f * u, tr = 2.6f * u;
      const std::string l1 = Upper(L("Opciones del port", "Port options"));
      const std::string l2 = Upper(L(kPages[g_page].name));
      TrackedText(dl, font, size, P(214, 41), cream, "\xC2\xBB", 0);
      TrackedText(dl, font, size, P(229, 41), cream, l1.c_str(), tr);
      TrackedText(dl, font, size, P(214, 61), cream, "\xC2\xBB\xC2\xBB", 0);
      TrackedText(dl, font, size, P(240, 61), cream, l2.c_str(), tr);
      char fps[64];
      std::snprintf(fps, sizeof(fps), "%.0f FPS  %.1f MS", io.Framerate, io.Framerate > 0 ? 1000.0f / io.Framerate : 0.0f);
      const float fs = 15.0f * u, fw = TrackedWidth(font, fs, fps, 2.0f * u);
      TrackedText(dl, font, fs, ImVec2(P(1152, 0).x - fw, P(0, 44).y), Col(kTextDim), fps, 2.0f * u);
    }

    // ---- secciones: lista con casillas de aspa, como la del juego
    for (int p = 0; p < kPageCount; ++p) {
      const float y = 137 + 45.0f * p;
      const bool sel = p == g_page;
      const std::string name = Upper(L(kPages[p].name));
      ImGui::SetCursorScreenPos(P(130, y - 4));
      ImGui::PushID(p);
      if (ImGui::InvisibleButton("##page", ImVec2(300 * u, 44 * u))) g_page = p;
      const bool hot = ImGui::IsItemHovered() || ImGui::IsItemFocused();
      ImGui::PopID();
      ListBox(dl, P(136, y), 36 * u, sel);
      const float size = 25.0f * u, tr = 3.4f * u;
      TrackedText(dl, font, size, P(184, y + 4), sel ? bright : hot ? cream : dim, name.c_str(), tr);
      if (sel) {
        const float end = P(184, 0).x + TrackedWidth(font, size, name.c_str(), tr) + 14 * u;
        const float ly = P(0, y + 18).y;
        if (end < P(428, 0).x) dl->AddLine(ImVec2(end, ly), ImVec2(P(428, 0).x, ly), Col(kText, 0.35f), 1.0f);
        dl->AddRect(P(428, y + 12), P(440, y + 24), Col(kText, 0.6f));
      }
    }

    // ---- contenido de la sección
    const ImVec2 body_a = P(452, 112), body_b = P(1160, 546);
    ImGui::SetCursorScreenPos(body_a);
    {
      StyleScope body;
      body.V(ImGuiStyleVar_WindowPadding, ImVec2(12 * g_s, 4 * g_s));
      if (ImGui::BeginChild("##body", ImVec2(body_b.x - body_a.x, body_b.y - body_a.y),
                            ImGuiChildFlags_NavFlattened | ImGuiChildFlags_AlwaysUseWindowPadding)) {
        if (g_page_shown != g_page) {
          ImGui::SetScrollY(0);
          g_page_shown = g_page;
        }
        g_desc = nullptr;
        g_desc_focused = false;
        {
          FontScope f(18.0f * g_s);
          ImGui::TextColored(kTextDim, "%s", L(kPages[g_page].desc));
        }

        if (g_page == kGraficos) DrawPresets();
        if (g_page == kRendimiento) {
          SectionTitle(L("EN DIRECTO", "LIVE"));
          DrawPerformance();
        }
        if (g_page == kSistema) {
          DrawSystem();
        } else {
          bool any = false, has_advanced = false;
          const auto draw = [&](bool advanced) {
            const char* last_section = nullptr;
            for (const Item& it : Items()) {
              if (it.page != g_page || !Visible(it)) continue;
              if (Advanced(it) != advanced) {
                has_advanced |= !advanced;
                continue;
              }
              if (!last_section || std::strcmp(last_section, it.section.es) != 0) {
                SectionTitle(L(it.section));
                last_section = it.section.es;
              }
              DrawItem(it);
              any = true;
            }
          };
          draw(false);
          if (has_advanced) {
            ImGui::Dummy(ImVec2(0, 6 * g_s));
            const ImVec2 ap = ImGui::GetCursorScreenPos();
            if (ImGui::Button(L("      Opciones avanzadas###adv", "      Advanced options###adv")))
              g_show_advanced = !g_show_advanced;
            ImGui::RenderArrow(ImGui::GetWindowDrawList(),
                               ImVec2(ap.x + 10 * g_s, ap.y + ImGui::GetStyle().FramePadding.y), Col(kText),
                               g_show_advanced ? ImGuiDir_Down : ImGuiDir_Right);
            if (g_show_advanced) draw(true);
          }
          if (any) {
            ImGui::Dummy(ImVec2(0, 6 * g_s));
            if (ImGui::Button(L("Restablecer esta sección", "Reset this section")))
              g_reset_target = g_page;
          }
        }
        ImGui::Dummy(ImVec2(0, 10 * g_s));
      }
      ImGui::EndChild();
    }

    // ---- descripción abajo a la izquierda, como «Continue with the mission.»
    {
      const char* desc = g_desc ? g_desc : L(kPages[g_page].desc);
      const float size = 19.0f * u;
      const ImVec2 dp = P(136, 562);
      dl->AddText(font, size, ImVec2(dp.x + 1.3f * u, dp.y + 1.3f * u), IM_COL32(0, 0, 0, 150), desc, nullptr, 1010 * u);
      dl->AddText(font, size, dp, cream, desc, nullptr, 1010 * u);
    }

    // ---- cambios pendientes de reinicio, abajo a la izquierda
    bool pending = false;
    for (const Item& it : Items()) pending |= PendingRestart(it);
    if (pending) {
      FontScope f(17.0f * g_s);
      ImGui::SetCursorScreenPos(P(136, 650));
      ImGui::AlignTextToFramePadding();
      ImGui::TextColored(kAmber, "%s", L("Hay cambios que se aplican al reiniciar.", "Some changes apply after a restart."));
      ImGui::SameLine();
      if (ImGui::Button(L("Reiniciar ahora", "Restart now"))) Restart();
    }

    // ---- botones abajo a la derecha, como «(A) OK (B) CANCEL» del juego (se pueden pulsar con el ratón)
    {
      struct Prompt {
        PadButton a, b;
        bool two;
        const char* text;
        int action;  // 0 nada, 1 cerrar, 2 sección anterior, 3 sección siguiente
      };
      const Prompt prompts[] = {
          {PadButton::kLB, PadButton::kRB, true, L("Sección", "Section"), 0},
          {PadButton::kY, PadButton::kY, false, L("Por defecto", "Default"), 0},
          {PadButton::kA, PadButton::kA, false, "OK", 0},
          {PadButton::kB, PadButton::kB, false, L("Volver", "Back"), 1},
      };
      const float size = 23.0f * u, tr = 2.4f * u, r = 9.5f * u, cy = P(0, 665).y;
      float x = P(1152, 0).x;
      for (int i = int(std::size(prompts)) - 1; i >= 0; --i) {
        const Prompt& pr = prompts[i];
        const std::string t = Upper(pr.text);
        const float tw = TrackedWidth(font, size, t.c_str(), tr);
        const float gw = pr.two ? r * 2.5f * 2 + 4 * u : r * 2;
        const float x0 = x - tw - 7 * u - gw;
        if (pr.two) {
          DrawPadGlyph(dl, ImVec2(x0 + r * 1.25f, cy), r, pr.a);
          DrawPadGlyph(dl, ImVec2(x0 + r * 3.75f + 4 * u, cy), r, pr.b);
          if (pr.a == PadButton::kLB) {
            ImGui::SetCursorScreenPos(ImVec2(x0, cy - r));
            if (ImGui::InvisibleButton("##lb", ImVec2(r * 2.5f, r * 2))) g_page = (g_page + kPageCount - 1) % kPageCount;
            ImGui::SetCursorScreenPos(ImVec2(x0 + r * 2.5f + 4 * u, cy - r));
            if (ImGui::InvisibleButton("##rb", ImVec2(r * 2.5f, r * 2))) g_page = (g_page + 1) % kPageCount;
          }
        } else {
          DrawPadGlyph(dl, ImVec2(x0 + r, cy), r, pr.a);
        }
        TrackedText(dl, font, size, ImVec2(x - tw, cy - size * 0.52f), cream, t.c_str(), tr);
        if (pr.action == 1) {
          ImGui::SetCursorScreenPos(ImVec2(x0, cy - r * 1.2f));
          if (ImGui::InvisibleButton("##close", ImVec2(x - x0, r * 2.4f))) g_visible.store(false);
        }
        x = x0 - 24 * u;
      }
    }

    // ---- confirmación de salir del juego
    if (g_quit_confirm && !ImGui::IsPopupOpen("##quit")) ImGui::OpenPopup("##quit");
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f), ImGuiCond_Always,
                            ImVec2(0.5f, 0.5f));
    {
      StyleScope qm;
      qm.V(ImGuiStyleVar_WindowPadding, ImVec2(28 * g_s, 24 * g_s));
      if (ImGui::BeginPopupModal("##quit", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoTitleBar)) {
        {
          FontScope f(26.0f * g_s);
          ImGui::TextUnformatted(L("¿Salir del juego?", "Quit the game?"));
        }
        {
          FontScope f(18.0f * g_s);
          ImGui::TextColored(kTextDim, "%s",
                             L("Lo que no hayas guardado en la partida se perderá. Los ajustes ya están guardados.",
                               "Anything not saved in your game will be lost. Settings are already saved."));
        }
        ImGui::Dummy(ImVec2(0, 10 * g_s));
        StyleScope qp;
        qp.V(ImGuiStyleVar_FramePadding, ImVec2(16 * g_s, 10 * g_s));
        {
          StyleScope qb;
          qb.C(ImGuiCol_Button, ImVec4(0.55f, 0.16f, 0.16f, 0.9f));
          qb.C(ImGuiCol_ButtonHovered, ImVec4(0.75f, 0.22f, 0.22f, 1.0f));
          if (ImGui::Button(L("Salir del juego", "Quit game"), ImVec2(220 * g_s, 0))) {
            g_quit_confirm = false;
            ImGui::CloseCurrentPopup();
            QuitGame("menú F4");
          }
        }
        ImGui::SameLine(0, 12 * g_s);
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        if (ImGui::Button(L("Seguir jugando", "Keep playing"), ImVec2(220 * g_s, 0)) ||
            ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false) || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
          g_quit_confirm = false;
          ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
      } else if (g_quit_confirm && !ImGui::IsPopupOpen("##quit")) {
        g_quit_confirm = false;
      }
    }

    // ---- confirmación de restablecer
    if (g_reset_target != -2 && !ImGui::IsPopupOpen("##confirm")) ImGui::OpenPopup("##confirm");
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f),
                            ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    StyleScope modal;
    modal.V(ImGuiStyleVar_WindowPadding, ImVec2(24 * g_s, 20 * g_s));
    if (ImGui::BeginPopupModal("##confirm", nullptr,
                               ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoTitleBar)) {
      {
        FontScope f(24.0f * g_s);
        ImGui::TextUnformatted(g_reset_target < 0
                                   ? L("¿Restablecer todos los ajustes?", "Reset all settings?")
                                   : L("¿Restablecer esta sección?", "Reset this section?"));
      }
      ImGui::TextColored(kTextDim, "%s",
                         L("Vuelven a sus valores por defecto y se guardan.",
                           "They go back to their defaults and are saved."));
      ImGui::Dummy(ImVec2(0, 8 * g_s));
      if (ImGui::Button(L("Restablecer", "Reset"), ImVec2(180 * g_s, 0))) {
        ResetPage(g_reset_target);
        g_reset_target = -2;
        ImGui::CloseCurrentPopup();
      }
      ImGui::SameLine();
      if (ImGui::Button(L("Cancelar", "Cancel"), ImVec2(180 * g_s, 0)) ||
          ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false) ||
          ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        g_reset_target = -2;
        ImGui::CloseCurrentPopup();
      }
      ImGui::EndPopup();
    } else if (g_reset_target != -2 && ImGui::IsPopupOpen("##confirm") == false) {
      // El popup se cerró por fuera (Esc): cancela.
      g_reset_target = -2;
    }
  }
  ImGui::End();
  ImGui::PopFont();
}

}  // namespace ac6::menu

// Pantalla de contenido descargable: su botón X (evento 141) abriría la tienda de Xbox LIVE; abre este menú.
PPC_EXTERN_FUNC(__imp__rex_sub_821AF7C0);
PPC_FUNC_IMPL(rex_sub_821AF7C0) {
  PPC_FUNC_PROLOGUE();
  if (ctx.r4.s32 == 141 && REXCVAR_GET(ac6_menu_in_game)) {
    ac6::menu::OpenFromGameMenu();
    return;
  }
  __imp__rex_sub_821AF7C0(ctx, base);
}

// Condiciones de los guiones de menú del juego (variables 100-116; valor en *r5). La 105 es «sesión de
// Xbox LIVE» y apaga «ONLINE» y «BAZAR XBOX LIVE» en el menú principal. Allí vale 1 para que se pueda
// elegir «OPCIONES DEL PORT»; ONLINE queda seleccionable, pero el juego no hace nada al pulsarla.
PPC_EXTERN_FUNC(__imp__rex_sub_821AE590);
PPC_FUNC_IMPL(rex_sub_821AE590) {
  PPC_FUNC_PROLOGUE();
  const int32_t id = ctx.r4.s32;
  const uint32_t out = ctx.r5.u32;
  __imp__rex_sub_821AE590(ctx, base);
  if (id == 105 && out && REXCVAR_GET(ac6_menu_in_game) && ac6::menu::OnMainMenuScreen()) PPC_STORE_U32(out, 1);
}