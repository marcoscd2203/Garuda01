#pragma once
// AC6Recomp: familia del mando activo (sin depender de las cabeceras de SDL).

namespace rex::input::sdl {

// Familia del último mando usado (o conectado si aún no se ha tocado ninguno), para que el juego
// muestre los iconos de botones adecuados. Se actualiza en el hilo de eventos; se lee desde cualquiera.
enum class PadFamily : int { kNone = 0, kXbox360 = 1, kXboxOne = 2, kPlayStation = 3, kNintendo = 4 };
PadFamily ActivePadFamily();

}  // namespace rex::input::sdl
