#pragma once
// Modo VTOL del Harrier (mod «Aviones adicionales»): vuelo estacionario, subida y bajada verticales.
//
// Se activa y desactiva con LT a fondo + clic del stick izquierdo (L3) o con la tecla de la acción «vtol» del
// teclado (H por defecto). Con el modo activo:
//   - RT sube y LT baja; el stick izquierdo desplaza el avión adelante, atrás y a los lados; LB/RB lo giran.
//   - El juego recibe el stick y los gatillos en reposo y LB+RB (su piloto automático, que nivela el avión) mientras
//     no se pulse LB o RB.
//   - El paso de fuerzas del jugador fija la posición (actor+80) y la velocidad ([1312..1320]) a las del vuelo
//     estacionario, y anula la velocidad mínima ([1280]). Al salir, el avión vuelve al vuelo normal con impulso.
#include <cstdint>

namespace ac6::vtol {
// Cada lectura del mando del jugador 1 (después del teclado y del guion de pruebas).
void OnPad(uint8_t* base, uint32_t state_ptr, bool key_held);
// Paso de fuerzas del avión del jugador cuando es el Harrier (antes y después del paso del juego).
void BeforeStep(uint8_t* base, uint32_t fm);
void AfterStep(uint8_t* base, uint32_t fm, uint32_t actor);
// Llamado en cada paso del jugador que no es el Harrier: desactiva el modo.
void NotHarrier(uint8_t* base, uint32_t fm);
}  // namespace ac6::vtol
