#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>

namespace rex::filesystem {

// AC6Recomp: lee la imagen del disco en segundo plano para dejarla en la caché del sistema (disc_preload.cpp).
void StartDiscPreload(const std::filesystem::path& iso, size_t size);
// Otra carpeta que precargar tras la traducción (DLC). Llamar antes de montar la ISO.
void AddDiscPreloadDir(const std::filesystem::path& dir);
// Anota qué parte de la imagen ha leído el juego (orden de la precarga de la próxima sesión).
void NoteDiscRead(size_t offset, size_t length);
// Detiene la precarga (entre lecturas) mientras paused: en vuelo el disco es del juego.
void SetDiscPreloadPaused(bool paused);
// Trabajo del port que la precarga hace en su hilo, tras sus archivos pequeños y antes de los bloques de la imagen
// (p. ej. las texturas HD de los menús). Devuelve false si se quedó sin memoria. Llamar antes de montar la ISO.
void AddDiscPreloadTask(std::function<bool()> task);
// Para esas tareas: espera mientras el juego lee del disco o está en vuelo.
void DiscPreloadYield();
// Espera (hasta max_ms) a que el juego lleve un rato sin leer del disco; no mira la pausa del vuelo.
void DiscWaitGameReadIdle(int max_ms);
// Para esas tareas: si caben bytes más sin bajar de la memoria libre que la precarga respeta.
bool DiscPreloadHasRoom(uint64_t bytes);
// Para hilos de trabajo por adelantado (precargas): calidad de servicio «eco» de Windows 11 (EcoQoS). El sistema
// los lleva a los núcleos eficientes y a la frecuencia más baja; no afecta a los hilos del juego ni al audio.
void SetBackgroundEfficiency();
// Pantalla de preparación del primer inicio (el juego aún no ha arrancado): la precarga lee sin esperas ni prioridad
// baja mientras foreground; al quitarlo sigue en segundo plano con el resto de la imagen.
void SetDiscPreloadForeground(bool foreground);
// Avance de lo que espera la preparación (archivos del port, texturas HD y bloques calientes); true al terminarlo
// (o si no hay precarga).
bool DiscPreloadProgress(uint64_t& done, uint64_t& total);
// Para las tareas: bytes leídos (avance de la preparación).
void DiscPreloadNoteProgress(uint64_t bytes);
// Imagen del disco montada (vacía si el juego usa archivos sueltos).
std::filesystem::path DiscPreloadImagePath();

}  // namespace rex::filesystem
