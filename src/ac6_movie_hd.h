// AC6Recomp - videos del disco remasterizados (la apertura del juego).
//
// Los videos de moviepack.bin son WMV de 1280x720 a 29,97 cuadros/s con la cabecera retocada por Namco. No se leen
// aparte: el propio juego los decodifica y el port toma sus cuadros.
//   1. Volcado (compilación, `ac6_movie_dump = carpeta`): con el juego reproduciendo un video, cada cuadro nuevo del
//      decodificador se guarda en <carpeta>/<posición en moviepack.bin, 8 hex>/<cuadro, 5 cifras>.jpg; al terminar el
//      video se escribe fin.txt con el número de cuadros.
//   2. Real-ESRGAN (herramientas/remaster/video.py) los agranda x2.
//   3. Codificación (`ac6_movie_encode = carpeta|salida.mp4`): Garuda.exe arma el MP4 H.264 con Media Foundation y
//      termina sin arrancar el juego.
//   4. Reproducción (`ac6_movie_hd`, activado): si existe <remaster>/videos/<posición>.mp4, la composición Vulkan
//      pinta el cuadro HD del mismo número en lugar del del juego. El sonido, los tiempos y los subtítulos siguen
//      siendo los del juego.
#pragma once

#include <cstdint>
#include <functional>

namespace ac6::movie_hd {

// OnPostSetup: con ac6_movie_encode, codifica y termina el proceso (no vuelve). Con ac6_movie_dump, empieza a volcar.
void Start();
void Shutdown();

// Hilo de la composición. tag: (posición << 32) | cuadro. Si hay cuadro HD para él, llama a `use` (R8G8B8A8, filas de
// `pitch` bytes) con el candado tomado y devuelve true.
bool Frame(uint64_t tag, const std::function<void(const uint8_t* rgba, uint32_t width, uint32_t height,
                                                  uint32_t pitch)>& use);

}  // namespace ac6::movie_hd
