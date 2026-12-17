#pragma once
// Modo VTOL del Harrier (mod «Aviones adicionales»): vuelo estacionario, subida y bajada verticales.
//
// Se activa y desactiva con un toque de L3 (desde el 15/12; del 14 al 15/12, la cruceta derecha) o con la tecla de la
// acción «vtol» del teclado (H por defecto). No entra solo: en vuelo normal el Harrier entra en pérdida como los demás
// (pedido del usuario, 15/12). Con el modo activo:
//   - Se lleva como un helicóptero (17/12): el stick izquierdo inclina el avión y la inclinación lo acelera; con
//     velocidad de avance, a un lado vira. RB sube y LB baja; LT y RT giran el morro. Sin mando, frena y queda quieto.
//   - El juego recibe el stick, los gatillos y LB/RB en reposo, sea cual sea su tipo de control.
//   - El paso de fuerzas del jugador fija la posición (actor+80) y la velocidad ([1312..1320]) a las del vuelo
//     estacionario, con inercia, y anula la velocidad mínima ([1280]) y el aviso de pérdida.
//   - Funciona también en la pista: con RB despega en vertical aunque esté parado.
//   - Se sale con otro toque de L3.
//   - Al bajar a menos de 200 m del suelo saca el tren solo, y lo recoge al salir del modo.
//   - Se posa en cualquier terreno sin daño (desde el 15/12): el daño que piden los contactos con el suelo (0x82233208:
//     aterrizaje fuera de pista y casco contra el terreno) se anula y el punto de contacto pasa a ser el suelo.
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
// Petición de daño pendiente del actor (bit 1 de actor+548; la cantidad en +556).
uint32_t DamageRequest(uint8_t* base, uint32_t actor);
// Después de los contactos con el suelo del avión del jugador (0x82233208): si en VTOL pidieron daño (choque con el
// terreno o aterrizaje fuera de pista), lo anula y el punto de contacto pasa a ser el suelo (pedido del usuario, 15/12).
void AfterContacts(uint8_t* base, uint32_t actor, uint32_t damage_before);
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
