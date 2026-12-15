#pragma once
// Modo VTOL del Harrier (mod «Aviones adicionales»): vuelo estacionario, subida y bajada verticales.
//
// Se activa y desactiva con la cruceta derecha (desde el 14/12; antes un toque de L3) o con la tecla de la acción «vtol» del
// teclado (H por defecto). También entra solo, como el AV-8 de Project Wingman, al mantener el freno 1 s por debajo de
// 300 km/h con el tren recogido o al quedarse sin velocidad (el Harrier no entra en pérdida). Con el modo activo:
//   - El stick izquierdo lo mueve adelante, atrás y a los lados; RB sube y LB baja; LT y RT lo giran (desde el 15/12).
//     Sin mando, el estabilizador lo deja quieto.
//   - El juego recibe el stick, los gatillos y LB/RB en reposo, sea cual sea su tipo de control.
//   - El paso de fuerzas del jugador fija la posición (actor+80) y la velocidad ([1312..1320]) a las del vuelo
//     estacionario, con inercia, y anula la velocidad mínima ([1280]) y el aviso de pérdida.
//   - Funciona también en la pista: con RB despega en vertical aunque esté parado.
//   - Se sale con la cruceta derecha.
//   - Al bajar a menos de 200 m del suelo saca el tren solo, y lo recoge al salir del modo.
//   - Al salir en el aire, las toberas vuelven atrás y el avión acelera recto hasta la velocidad de vuelo.
// Tren: L3 mantenido medio segundo lo saca o lo recoge en cualquier momento; por encima de
// 420 km/h se recoge solo.
#include <cstdint>

namespace ac6::vtol {
// Cada lectura del mando del jugador 1 (después del teclado y del guion de pruebas).
void OnPad(uint8_t* base, uint32_t state_ptr, bool key_held);
// Cada actualización del modelo de vuelo del Harrier del jugador (también parado y en la pista), antes del juego.
void Tick(uint8_t* base, uint32_t fm, uint32_t actor);
// Después del paso de fuerzas: posición, actitud y velocidad del vuelo estacionario.
void AfterStep(uint8_t* base, uint32_t fm, uint32_t actor);
// Después del paso en tierra: true si el avión está subiendo en vertical (hay que llamar a AfterStep).
bool GroundStep(uint8_t* base, uint32_t fm, uint32_t actor);
// Después del mantenimiento del contacto con la pista.
void AfterGroundState(uint8_t* base, uint32_t fm, uint32_t actor);
// Después del cálculo de la pérdida: sin aviso «STALL» en vuelo estacionario.
void AfterStall(uint8_t* base, uint32_t fm);
// Giro de las toberas en grados (0 = atrás, 98 = abajo) y empuje de sustentación 0-1 (0 con las toberas atrás).
float NozzleAngle();
float Lift();
// Pide sacar o recoger el tren (desde el hilo del mando).
void ToggleGear();
// Llamado en cada paso del jugador que no es el Harrier: desactiva el modo.
void NotHarrier(uint8_t* base, uint32_t fm);
}  // namespace ac6::vtol
