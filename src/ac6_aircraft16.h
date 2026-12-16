#pragma once

#include <cstdint>
#include <string>

#include <rex/ppc.h>

// Avión 16: el Harrier del mod «Aviones adicionales» como avión NUEVO del hangar. El juego solo
// tiene sitio para 15 (tablas de la partida, precios, recursos), así que el 16 es un nodo propio en
// la lista del hangar que por dentro usa el comportamiento del F-2A (id 5) con sus propios modelos,
// precio, armas y compras. El F-2A no cambia: conserva su sitio, sus compras y sus datos.
namespace ac6::aircraft16 {

using GuestFunc = void (*)(PPCContext&, uint8_t*);

// Hay datos del avión 16 servidos en esta ejecución.
bool Available();
// El jugador lleva el avión 16 (elegido en el hangar).
bool Selected(uint8_t* base);
// El jugador lleva un invitado que no es el Harrier (F-15 S/MTD): motor encendido a la vista por las toberas.
bool SelectedJet(uint8_t* base);
// Jugador de la última lista de aviones del hangar (0 jugador, 1 compañero, 4 tienda). Para las pruebas.
uint32_t HangarPlayer();
// Consulta 0x8214DE20 del menú del hangar. Devuelve false si el avión 16 no interviene.
bool SelectionStat(PPCContext& ctx, uint8_t* base, GuestFunc original);

// El Harrier lleva las dos especiales del conjunto elegido en el hangar. SELECT (BACK) pasa en vuelo por misiles, primera
// y segunda, igual que el botón de cambio de arma del juego. Hilo de entrada; quita SELECT de lo que ve el juego.
void PadWeapon(uint16_t& buttons);
// WEAPON SELECT del Harrier en dos pasos: en el primero la A no llega al menú (se anota la especial resaltada) y en el
// segundo B vuelve al primero. Hilo de entrada.
void PadHangar(uint8_t* base, uint16_t& buttons);
// Texto del aviso del paso (1/2 o 2/2) mientras se eligen las especiales del Harrier; vacío fuera de ahí.
std::string HangarNotice();
// Hilo de la simulación, antes y después de la actualización de armas del jugador.
void BeforeWeaponUpdate(PPCContext& ctx, uint8_t* base, uint32_t actor);
void AfterWeaponUpdate(uint8_t* base, uint32_t actor);
// El juego arma de nuevo al jugador con la munición de la misión.
void OnRearm(uint8_t* base, uint32_t actor);

}  // namespace ac6::aircraft16
