#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// Mod «Aviones adicionales»: aviones traídos de otros juegos (por ahora Project Wingman) que se
// AÑADEN a los 15 de AC6, sin ocupar el hueco de ninguno. El paquete
// mods/aviones-adicionales/aviones.pak trae sus entradas de DATA (modelo y pinturas) ya
// comprimidas, con números que el disco no tiene; el port las sirve tras el final de DATA01.PAC,
// como la traducción, y ac6_aircraft16.cpp añade sus filas a la tabla. El disco no se modifica.
namespace ac6::aircraft_mods {

// Carga el paquete si el mod está activo. Devuelve true si hay algo que servir.
bool Init();
bool Enabled();

// SHA-256 (hex) de la DATA.TBL del disco para la que se hizo el paquete.
const std::string& DiscTblSha();
// Filas nuevas (más allá de las del disco), listas para añadir al final de la tabla.
struct Row {
  uint32_t index, group, pos, csize, dsize;
};
std::vector<Row> NewRows(uint32_t count);
// Entradas que sustituyen a una del disco (solo paquetes de prueba hechos con --prueba-en-hueco).
void PatchTbl(std::vector<uint8_t>& tbl);
// Zona virtual de DATA01.PAC que sirve el mod: [Base(), Base() + Size()).
uint64_t Base();
uint64_t Size();
size_t Read(uint8_t* dst, size_t len, uint64_t off);
// Rechaza el paquete (la tabla del disco no coincide).
void Reject();
}  // namespace ac6::aircraft_mods
