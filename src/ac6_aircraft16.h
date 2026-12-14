#pragma once

#include <cstdint>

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
// Consulta 0x8214DE20 del menú del hangar. Devuelve false si el avión 16 no interviene.
bool SelectionStat(PPCContext& ctx, uint8_t* base, GuestFunc original);

// Selector de especiales en misión (el Harrier lleva dos de sus tres): L3 sin LT a fondo pasa la cruceta de
// las órdenes al compañero a elegir el arma. Hilo de entrada; quita al juego los botones que usa.
void PadSelector(uint16_t& buttons, uint8_t left_trigger);
// Hilo de la simulación, antes de la actualización de armas del jugador: aplica el cambio pedido.
void BeforeWeaponUpdate(PPCContext& ctx, uint8_t* base, uint32_t actor);

struct SelectorHud {
  bool show = false, mode = false;
  int active = 0;
  const char* names[2] = {};
};
SelectorHud GetSelectorHud();
// En el hangar, con la primera especial apuntada: su nombre (nullptr si no hay).
const char* HangarHint();

}  // namespace ac6::aircraft16
