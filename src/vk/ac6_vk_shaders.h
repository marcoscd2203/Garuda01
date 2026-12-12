#pragma once
// AC6 Vulkan, paso 10 (PENDIENTES.md): shaders del juego a SPIR-V. Al crear el objeto shader se
// copia su contenedor (parte virtual en el objeto + microcódigo físico) y unos hilos aparte lo
// traducen con XenosRecomp (HLSL) y DXC (SPIR-V), con caché en memoria y en disco por hash.
// Código propio; XenosRecomp (hedge-dev) y DXC (Microsoft) son MIT/LLVM.

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace ac6::vk::shaders {

// Paso 12: entrada de vértice de un VS (de sus vfetch). offset y stride en palabras de 32 bits;
// fetch_slot = constante de fetch de vértices (0-95); format = formato de vértice de Xenos.
struct VertexInput {
  uint32_t location, fetch_slot, offset, stride, format;
  uint8_t is_signed, is_normalized, is_uint, usage;
  // Posición (instrucciones de 3 palabras) de la vfetch y de la última completa en el microcódigo
  // físico: el paso 12 las lee ya parcheadas por D3D en cada draw.
  uint32_t instr = 0, fetch_instr = 0;
};

// Paso 13: textura que lee el shader (constante de fetch 0-31 y dimensión de XenosRecomp:
// 0 1D, 1 2D, 2 3D, 3 cubo).
struct TextureUse {
  uint32_t slot, dimension;
};

// Registro de destino y máscara (componentes que escribe) de una vfetch, de sus dos primeras palabras.
inline uint32_t FetchDestination(uint32_t w0, uint32_t w1) {
  uint32_t mask = 0;
  for (uint32_t i = 0; i < 4; ++i)
    if (((w1 >> (i * 3)) & 7) != 7) mask |= 1u << i;
  return ((w0 >> 12) & 63) | (mask << 8);
}

struct Translated {
  uint64_t hash = 0;
  bool pixel = false;
  bool ok = false;
  uint32_t spec_constants_mask = 0;  // constantes de especialización que usa el shader
  std::vector<uint32_t> spirv;
  std::vector<VertexInput> inputs;  // paso 12 (solo VS)
  std::vector<TextureUse> textures;  // paso 13
  std::vector<uint32_t> fetches;     // posición de cada vfetch, en el orden de g_VertexInfo
  std::vector<uint32_t> fetch_dst;   // registro de destino | máscara << 8 de cada una (contenedor)
};

// Arranca los hilos de traducción y carga DXC (dxcompiler.dll junto al exe o del SDK de Vulkan).
bool Start();
void Stop();

// Hilo del juego, tras inicializar el objeto shader: copia el contenedor y lo encola. Devuelve el
// hash del contenedor (0 si no es un contenedor válido).
uint64_t Submit(bool pixel, uint32_t object, const uint8_t* base);

// Traducción, si ya está hecha (nullptr si no existe o aún se está traduciendo).
std::shared_ptr<const Translated> Find(uint64_t hash);
// Precarga para los pipelines: la traducción guardada (caché en disco o pack del port) sin esperar a
// que el juego cree el shader. false si no está guardada.
bool Preload(uint64_t hash, bool pixel);
// Contador que sube con cada shader nuevo disponible (para no recorrer listas sin necesidad).
uint64_t Generation();
// Libera los precargados (los pipelines ya están creados).
void DropPreloaded();
// Compilador: traduce a la caché en disco los shaders sacados del disco (generar.py, paso shaders; archivo de
// ac6_vk_shader_blobs) sin arrancar el juego. Bloquea hasta terminar. Devuelve cuántos quedaron traducidos.
size_t TranslateBlobs(const std::filesystem::path& file);
// Pack de shaders traducidos que viene con el port.
std::filesystem::path PackFile();
// Paso 12: traducción del último shader creado en esa dirección de objeto del juego.
std::shared_ptr<const Translated> FindObject(uint32_t object, uint32_t wait_ms = 0);

// HLSL propio (pases internos del renderer) a SPIR-V, con los mismos argumentos que los shaders del
// juego (el VS invierte Y). Requiere Start().
bool CompileHlsl(const std::string& hlsl, bool pixel, std::vector<uint32_t>& out, std::string& errors);

// Espera a que se vacíe la cola de traducción (reproducción y pruebas).
void WaitIdle();

// Lista de pipelines usados (junto a los shaders) y la que viene con el port.
std::filesystem::path PipelineCacheFile();
std::filesystem::path PipelineSeedFile();

// Para la precarga: shaders pedidos hasta ahora y si la cola de traducción está vacía.
uint64_t Progress(bool& idle);

std::string Summary();

}  // namespace ac6::vk::shaders
