#pragma once
// AC6Recomp: NVIDIA Reflex. El presentador Vulkan pone aquí su función; el hilo del juego la llama al
// empezar cada cuadro (espera lo justo y marca el inicio) y el procesador de órdenes numera lo que presenta.
#include <atomic>
#include <cstdint>

namespace rex::graphics::ac6reflex {

inline std::atomic<void (*)(uint64_t frame)> begin_frame{nullptr};
inline std::atomic<uint64_t> game_frame{0};   // cuadro que está haciendo el juego
inline std::atomic<uint64_t> swap_frame{0};   // intercambios ya recibidos por el procesador de órdenes
inline std::atomic<uint64_t> present_id{0};   // número de la siguiente presentación

// Hay cuadros generados: cada imagen nueva despierta enseguida al hilo que presenta.
inline std::atomic<bool> frame_generation{false}, low_latency{false};
// La GPU va al límite (tiempo de GPU por cuadro cerca del intervalo del objetivo de FPS; lo calcula el renderer).
// Con «boost», Reflex solo sube los relojes mientras es así: con la GPU sobrada, el boost la mantiene ocupada
// (~95 % de carga del motor 3D frente a ~16 % con «on» en una RTX 3070 Ti, 13/12/2026) sin dar nada a cambio.
inline std::atomic<bool> gpu_bound{false};
inline bool PresentAtOnce() {
  return frame_generation.load(std::memory_order_relaxed) || low_latency.load(std::memory_order_relaxed);
}

// Números por cuadro: el generado va a la mitad, delante del real; los demás quedan para los repintados.
inline constexpr uint64_t kIdsPerFrame = 16;
inline uint64_t RealId(uint64_t frame) { return (frame + 1) * kIdsPerFrame; }

inline void NextGameFrame() {
  const uint64_t frame = game_frame.fetch_add(1) + 1;
  if (auto f = begin_frame.load()) f(frame);
}

}  // namespace rex::graphics::ac6reflex
