// AC6Recomp - opciones del mando y motor de cheats (ver ac6_pad_cheats.cpp).
#pragma once

#include <cstdint>

namespace ac6::padcheats {

// Sobre el XINPUT_STATE del juego tras un sondeo correcto (mando real).
void ApplyPadOptions(uint8_t* base, uint32_t state_ptr);

// Aplica los cheats activos; se llama en cada sondeo del mando de user 0.
void CheatsTick(uint8_t* base);

}  // namespace ac6::padcheats
