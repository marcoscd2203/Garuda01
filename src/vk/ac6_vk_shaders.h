#pragma once
// AC6 Vulkan, paso 10 (PENDIENTES.md): shaders del juego a SPIR-V. Al crear el objeto shader se
// copia su contenedor (parte virtual en el objeto + microcódigo físico) y unos hilos aparte lo
// traducen con XenosRecomp (HLSL) y DXC (SPIR-V), con caché en memoria y en disco por hash.
// Código propio; XenosRecomp (hedge-dev) y DXC (Microsoft) son MIT/LLVM.

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace ac6::vk::shaders {

struct Translated {
  uint64_t hash = 0;
  bool pixel = false;
  bool ok = false;
  uint32_t spec_constants_mask = 0;  // constantes de especialización que usa el shader
  std::vector<uint32_t> spirv;
};

// Arranca los hilos de traducción y carga DXC (dxcompiler.dll junto al exe o del SDK de Vulkan).
bool Start();
void Stop();

// Hilo del juego, tras inicializar el objeto shader: copia el contenedor y lo encola. Devuelve el
// hash del contenedor (0 si no es un contenedor válido).
uint64_t Submit(bool pixel, uint32_t object, const uint8_t* base);

// Traducción, si ya está hecha (nullptr si no existe o aún se está traduciendo).
std::shared_ptr<const Translated> Find(uint64_t hash);

// Espera a que se vacíe la cola de traducción (reproducción y pruebas).
void WaitIdle();

std::string Summary();

}  // namespace ac6::vk::shaders
