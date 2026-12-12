// AC6Recomp - copia del sonido que sale por los altavoces (estéreo, 48 kHz, float entrelazado)
// para grabar video. Se llama desde el hilo de audio, también con audio_mute.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>

namespace rex::audio {
using Ac6AudioTap = void (*)(const float* samples, size_t frames);
inline std::atomic<Ac6AudioTap> ac6_audio_tap{nullptr};
// Cuadros de sonido que el juego entregó al mezclador (sin el silencio que mete el host). Las cinemáticas
// lo usan para saber si el sonido del juego siguió avanzando durante un tirón del hilo de render.
inline std::atomic<uint64_t> ac6_game_audio_frames{0};
}  // namespace rex::audio
