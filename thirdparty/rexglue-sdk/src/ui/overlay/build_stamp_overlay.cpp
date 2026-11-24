/**
 * @file        ui/overlay/build_stamp_overlay.cpp
 * @brief       Always-on build-stamp watermark. See build_stamp_overlay.h.
 *
 * @copyright   Copyright (c) 2026 Project Gracemeria
 * @license     BSD 3-Clause License
 */
#include <rex/ui/overlay/build_stamp_overlay.h>
#include <rex/cvar.h>
#include <rex/version.h>
#include <imgui.h>

#include <chrono>
#include <cstdio>
#include <string>

REXCVAR_DEFINE_BOOL(show_build_stamp, true, "UI",
                    "Draw the build-stamp watermark (short git commit hash) in the "
                    "lower-left corner. On by default; set false to hide it.");
// AC6Recomp: contador de FPS pequeño.
REXCVAR_DEFINE_BOOL(show_fps, false, "UI",
                    "Muestra un contador pequeño de FPS (cuadros presentados por segundo y "
                    "milisegundos por cuadro) en una esquina de la pantalla.");
REXCVAR_DEFINE_INT32(show_fps_corner, 1, "UI",
                     "Esquina del contador de FPS: 0 arriba a la izquierda, 1 arriba a la "
                     "derecha, 2 abajo a la izquierda, 3 abajo a la derecha.");

namespace rex::ui {

// AC6Recomp: motor gráfico activo (lo pone la aplicación al crear el renderer).
std::string ac6_engine_label;
bool ac6_engine_fallback = false;

BuildStampOverlay::BuildStampOverlay(ImGuiDrawer* imgui_drawer) : ImGuiDialog(imgui_drawer) {}

void BuildStampOverlay::OnDraw(ImGuiIO& io) {
  if (REXCVAR_GET(show_fps)) {
    DrawFps(io);
  }
  // Al arrancar, el motor activo: 8 s (30 si Vulkan no pudo iniciarse).
  if (!ac6_engine_label.empty()) {
    static const auto start = std::chrono::steady_clock::now();
    const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    if (s < (ac6_engine_fallback ? 30.0 : 8.0)) {
      const ImVec2 at(io.DisplaySize.y * 0.02f, io.DisplaySize.y * 0.02f);
      auto* list = ImGui::GetForegroundDrawList();
      list->AddText(ImVec2(at.x + 1, at.y + 1), IM_COL32(0, 0, 0, 220), ac6_engine_label.c_str());
      list->AddText(at, ac6_engine_fallback ? IM_COL32(255, 120, 90, 255) : IM_COL32(150, 220, 255, 255),
                    ac6_engine_label.c_str());
    }
  }
  if (!REXCVAR_GET(show_build_stamp))
    return;

  const float margin = io.DisplaySize.y * 0.02f;
  const ImVec2 size = ImGui::CalcTextSize(REXGLUE_BUILD_HASH_STAMP);
  ImGui::SetNextWindowPos(ImVec2(margin, io.DisplaySize.y - size.y - margin));
  ImGui::SetNextWindowSize(ImVec2(0, 0));
  ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 1.0f, 1.0f, 0.5f));
  if (ImGui::Begin("##buildstamp", nullptr,
                   ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground |
                       ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav |
                       ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize)) {
    ImGui::TextUnformatted(REXGLUE_BUILD_HASH_STAMP);
  }
  ImGui::End();
  ImGui::PopStyleColor();
}

void BuildStampOverlay::DrawFps(ImGuiIO& io) {
  // Media de los cuadros presentados en el último medio segundo.
  using clock = std::chrono::steady_clock;
  const auto now = clock::now();
  ++fps_frames_;
  if (fps_window_start_ == clock::time_point()) {
    fps_window_start_ = now;
  }
  const double elapsed = std::chrono::duration<double>(now - fps_window_start_).count();
  if (elapsed >= 0.5) {
    fps_value_ = double(fps_frames_) / elapsed;
    fps_ms_ = fps_frames_ ? 1000.0 * elapsed / double(fps_frames_) : 0.0;
    fps_frames_ = 0;
    fps_window_start_ = now;
  }
  char text[48];
  std::snprintf(text, sizeof(text), "%.0f FPS  %.1f ms", fps_value_, fps_ms_);
  const float margin = io.DisplaySize.y * 0.015f;
  const ImVec2 size = ImGui::CalcTextSize(text);
  const ImVec2 pad(6.0f, 3.0f);
  const int corner = REXCVAR_GET(show_fps_corner) & 3;
  const float w = size.x + pad.x * 2.0f, h = size.y + pad.y * 2.0f;
  const float x = (corner & 1) ? io.DisplaySize.x - w - margin : margin;
  const float y = (corner & 2) ? io.DisplaySize.y - h - margin : margin;
  ImGui::SetNextWindowPos(ImVec2(x, y));
  ImGui::SetNextWindowSize(ImVec2(0, 0));
  ImGui::SetNextWindowBgAlpha(0.45f);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, pad);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 3.0f);
  const ImVec4 color = fps_value_ >= 57.0 ? ImVec4(0.55f, 1.0f, 0.55f, 0.95f)
                       : fps_value_ >= 45.0 ? ImVec4(1.0f, 0.85f, 0.35f, 0.95f)
                                            : ImVec4(1.0f, 0.45f, 0.4f, 0.95f);
  ImGui::PushStyleColor(ImGuiCol_Text, color);
  if (ImGui::Begin("##ac6fps", nullptr,
                   ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs |
                       ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoSavedSettings |
                       ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing)) {
    ImGui::TextUnformatted(text);
  }
  ImGui::End();
  ImGui::PopStyleColor();
  ImGui::PopStyleVar(3);
}

}  // namespace rex::ui
