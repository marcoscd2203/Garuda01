// AC6Recomp - lectura/escritura protegida de memoria para llvm-mingw (ver el .cpp). Trabajo propio.
#pragma once
#include <cstdint>

namespace ac6::safe {
// false si la dirección no se puede leer/escribir (en vez de cerrar el juego).
bool ReadU32(const uint32_t* p, uint32_t* out) noexcept;
bool WriteU32(uint32_t* p, uint32_t value) noexcept;
}  // namespace ac6::safe
