// AC6Recomp - guardado rápido por ranuras y reintento rápido de misión.
//
// F5: copia la partida actual (carpeta del perfil para AC6) en una ranura con fecha.
// F9: restaura la última ranura (antes guarda la partida actual en otra ranura); el juego la
//     lee al cargar la partida desde la pantalla de título.
// F7: en vuelo, reinicia la misión con el menú de pausa del juego (START, RETRY, YES).
//
// No es un estado guardado de emulador: el juego está recompilado a código nativo y no se puede
// congelar a mitad de misión. Ver PENDIENTES.md (23/11/2026).
#pragma once

#include <cstdint>
#include <string>

namespace ac6::quick {

// Registra las teclas (lo llama el menú de ajustes al crearse).
void RegisterBinds();
void UnregisterBinds();

// Tras el sondeo del mando del jugador 1: añade los botones de la secuencia de reintento.
void ApplyPad(uint8_t* base, uint32_t state_ptr, uint32_t& ret);

// Aviso en pantalla (vacío si no hay ninguno activo).
std::string Toast();

}  // namespace ac6::quick
