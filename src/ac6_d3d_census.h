#pragma once
#include <cstdint>

namespace ac6::d3dcensus {

// Después de cada draw del juego: vuelca el dispositivo si el censo está activo.
void OnDraw(uint32_t kind, uint32_t device, uint32_t prim, uint32_t count, const uint8_t* base);

}  // namespace ac6::d3dcensus
