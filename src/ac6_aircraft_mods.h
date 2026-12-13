#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// Mod «Aviones adicionales»: aviones traídos de otros juegos (por ahora Project Wingman) que
// ocupan el hueco de un avión de AC6. El paquete mods/aviones-adicionales/aviones.pak trae las
// entradas de DATA (modelo, pinturas y parámetros) ya comprimidas; el port las sirve tras el final
// de DATA01.PAC, como la traducción, y parchea su fila en DATA.TBL. El disco no se modifica.
namespace ac6::aircraft_mods {

// Carga el paquete si el mod está activo. Devuelve true si hay algo que servir.
bool Init();
bool Enabled();

// SHA-256 (hex) de la DATA.TBL del disco para la que se hizo el paquete.
const std::string& DiscTblSha();
// Apunta las filas de las entradas del mod a sus datos.
void PatchTbl(std::vector<uint8_t>& tbl);
// Zona virtual de DATA01.PAC que sirve el mod: [Base(), Base() + Size()).
uint64_t Base();
uint64_t Size();
size_t Read(uint8_t* dst, size_t len, uint64_t off);
// Rechaza el paquete (la tabla del disco no coincide).
void Reject();
}  // namespace ac6::aircraft_mods
