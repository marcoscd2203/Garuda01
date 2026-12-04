#pragma once
// AC6Recomp: plan del reescalado temporal (FSR 3.1, DLSS, XeSS) y de NIS para la composición Vulkan: jitter de la
// escena, reproyección de la cámara, movimiento por objeto, tamaño de salida y generación de cuadros. El trabajo de
// GPU lo hace la composición (native/ui/ac6_vk_compose.h). Código propio.

#include <array>
#include <cstdint>
#include <memory>
#include <unordered_set>
#include <utility>
#include <vector>

#include <native/ui/ac6_vk_compose.h>

namespace rex::graphics::ac6fsr {

// Hay un reescalador temporal elegido (present_effect = fsr3, dlss o xess).
bool Active();

// Matriz (4x4, filas) de un draw del cuadro actual, para la reproyección de la cámara.
void RecordDraw(uint64_t key, const float* rows16);

// Desplazamiento del cuadro actual en píxeles; falso si no hay jitter.
bool GetJitter(float& x_pixels, float& y_pixels);

// Jitter del cuadro que el renderer propio empieza a grabar (lo lleva él mismo). Falso sin reescalado temporal o si
// no se acumuló el cuadro anterior.
bool NextExternalJitter(float& x_pixels, float& y_pixels);

// La escena se reescala sin la interfaz, que se dibuja aparte.
bool PrehudEnabled();
// Draws que se mueven por su cuenta (sus vectores de movimiento van por objeto).
std::shared_ptr<const std::unordered_set<uint64_t>> DynamicKeys();

// Datos del cuadro del renderer propio: si hay profundidad, el jitter con el que se grabó y las matrices de sus draws
// (todas y las de los objetos con número propio).
using ExternalDraws = std::vector<std::pair<uint64_t, std::array<float, 16>>>;
// cameras: vista-proyección exacta de la escena (WVP · World⁻¹) de los draws que traen las dos matrices.
void SetExternalFrame(bool have_depth, float jitter_x, float jitter_y, const ExternalDraws& draws,
                      const ExternalDraws& objects, const std::vector<std::array<float, 16>>& cameras);

// Plan del reescalado del cuadro para la composición Vulkan; falso sin reescalador.
bool PlanVulkan(uint32_t render_width, uint32_t render_height, uint32_t output_width, uint32_t output_height,
                bool have_depth, bool have_ids, bool pwl, bool spatial_movie, ::ac6::vk::compose::TemporalPlan& out);
uint32_t VulkanMode();
bool FrameGenerationWanted();
// Tamaño de salida del reescalado (el de la ventana, con la proporción del juego); falso si no hay reescalado.
bool PlanOutput(uint32_t render_width, uint32_t render_height, uint32_t& output_width, uint32_t& output_height);

// Fin del cuadro: historial de matrices y jitter del siguiente.
void EndFrame();

}  // namespace rex::graphics::ac6fsr
