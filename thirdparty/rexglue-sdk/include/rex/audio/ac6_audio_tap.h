// AC6Recomp - copia del sonido que sale por los altavoces (estéreo, 48 kHz, float entrelazado)
// para grabar video. Se llama desde el hilo de audio, también con audio_mute.
#pragma once

#include <atomic>
#include <cstddef>

namespace rex::audio {
using Ac6AudioTap = void (*)(const float* samples, size_t frames);
inline std::atomic<Ac6AudioTap> ac6_audio_tap{nullptr};
}  // namespace rex::audio
