// AC6Recomp - grabación de video y capturas de pantalla.
//
// F8:  empieza o termina un video MP4 (H.264 + AAC) en la carpeta videos.
// F12: guarda una captura PNG en la carpeta capturas.
//
// Se graba la imagen final del juego (con su HUD, sin el menú F4 ni los avisos) a la resolución
// interna, y el sonido que sale por los altavoces.
#pragma once

#include <string>

namespace rex::ui {
class Presenter;
}

namespace ac6::media {

void Initialize(rex::ui::Presenter* presenter);
// Termina el video en curso (espera a que el archivo quede completo).
void Shutdown();

// Teclas (las registra el menú de ajustes al crearse).
void RegisterBinds();
void UnregisterBinds();

// Segundos de la grabación en curso; negativo si no se graba.
double RecordingSeconds();
// Aviso en pantalla (vacío si no hay ninguno activo).
std::string Toast();

}  // namespace ac6::media
