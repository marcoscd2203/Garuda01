#pragma once

// Traducción propia al español neutro: con user_language = 5 sirve el paquete
// traduccion/es-419/ac6_es419.pak en lugar del texto de España del disco.
namespace ac6::translation {

// Lee la configuración y, si aplica, carga el paquete e instala la lectura sustituta.
// Llamar después de cargar el toml y antes de que el juego lea DATA.TBL.
void Init();

bool Active();

}  // namespace ac6::translation
