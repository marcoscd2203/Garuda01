// AC6Recomp - registro del rendimiento de cada sesión de juego.
//
// Siempre activo (ac6_session_log): mientras se juega solo suma en un histograma. Al cerrar añade
// la sesión a rendimiento/historial.csv y a rendimiento/resumen.txt. Cada 30 s deja un borrador;
// si el juego se cierra mal, el siguiente arranque lo pasa al historial como cierre inesperado.
#pragma once

namespace ac6::session {

void Start();
// Cada imagen nueva del juego, con lo que duró la anterior.
void OnFrame(double ms);
// Escribe la sesión (solo la primera vez).
void Finish(const char* reason);

}  // namespace ac6::session
