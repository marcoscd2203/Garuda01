#pragma once

#include <cstddef>
#include <filesystem>

namespace rex::filesystem {

// AC6Recomp: lee la imagen del disco en segundo plano para dejarla en la caché del sistema (disc_preload.cpp).
void StartDiscPreload(const std::filesystem::path& iso, size_t size);
// Otra carpeta que precargar tras la traducción (DLC). Llamar antes de montar la ISO.
void AddDiscPreloadDir(const std::filesystem::path& dir);
// Anota qué parte de la imagen ha leído el juego (orden de la precarga de la próxima sesión).
void NoteDiscRead(size_t offset, size_t length);

}  // namespace rex::filesystem
