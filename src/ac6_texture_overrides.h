#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dxgiformat.h>

namespace ac6::textures {

// Dimensión de un DDS (cabecera DX10: los mismos valores que D3D10_RESOURCE_DIMENSION).
enum class DdsDimension : uint32_t { kUnknown = 0, kBuffer = 1, kTexture1D = 2, kTexture2D = 3, kTexture3D = 4 };

struct TextureSubresourceLayout {
  uint32_t row_pitch = 0;
  uint32_t slice_pitch = 0;
  uint32_t row_count = 0;
};

struct DdsSubresource {
  uint32_t width = 0;
  uint32_t height = 0;
  uint32_t depth = 1;
  uint32_t row_pitch = 0;
  uint32_t slice_pitch = 0;
  std::vector<uint8_t> data;
};

struct DdsImageData {
  DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
  DdsDimension dimension = DdsDimension::kUnknown;
  uint32_t width = 0;
  uint32_t height = 0;
  uint32_t depth_or_array_size = 1;
  uint32_t mip_count = 1;
  bool is_cube = false;
  std::vector<DdsSubresource> subresources;
};

struct TextureDumpMetadata {
  std::string stable_key;
  uint64_t texture_key_hash = 0;
  uint32_t base_page = 0;
  uint32_t mip_page = 0;
  uint32_t dimension = 0;
  uint32_t width = 0;
  uint32_t height = 0;
  uint32_t depth_or_array_size = 1;
  uint32_t mip_count = 1;
  uint32_t guest_format = 0;
  uint32_t endianness = 0;
  uint32_t dxgi_format = 0;
  bool tiled = false;
  bool packed_mips = false;
  bool signed_separate = false;
  bool scaled_resolve = false;
  uint64_t frame_index = 0;
  uint64_t signature_stable_id = 0;
  uint64_t active_vertex_shader_hash = 0;
  uint64_t active_pixel_shader_hash = 0;
  std::string signature_tags;
};

bool TextureSwapsEnabled();
bool TextureDumpEnabled();
bool TextureReplacementEnabled();
bool TextureReplacementSourcesPresent();  // opción activa y alguna carpeta de reemplazos con archivos

bool IsSupportedTextureSwapFormat(DXGI_FORMAT format);
bool GetTightTextureSubresourceLayout(DXGI_FORMAT format, uint32_t width, uint32_t height,
                                      TextureSubresourceLayout& out);
std::string DescribeDxgiFormat(DXGI_FORMAT format);

std::string BuildTextureStableKey(uint64_t texture_key_hash, uint32_t base_page, uint32_t mip_page,
                                  uint32_t dimension, uint32_t width, uint32_t height,
                                  uint32_t depth_or_array_size, uint32_t mip_count,
                                  uint32_t guest_format, uint32_t endianness, bool tiled,
                                  bool packed_mips, bool signed_separate, bool scaled_resolve);

std::filesystem::path GetTextureDumpDdsPath(std::string_view stable_key);
std::filesystem::path GetTextureDumpMetadataPath(std::string_view stable_key);
std::filesystem::path GetTextureDumpCurrentSessionRoot();
std::filesystem::path GetTextureDumpCurrentSessionDdsPath(std::string_view stable_key);
std::filesystem::path GetTextureDumpCurrentSessionMetadataPath(std::string_view stable_key);
std::filesystem::path GetTextureDumpCurrentSessionInfoPath();
bool DumpExists(std::string_view stable_key);
bool MirrorDumpToCurrentSession(std::string_view stable_key, std::string* error_out = nullptr);

std::optional<std::filesystem::path> ResolveReplacementDdsPath(std::string_view stable_key);

// AC6Recomp: remasterización. Las texturas se identifican por su contenido (huella de los datos
// del juego), no por su dirección: la misma imagen tiene la misma clave aunque el juego la cargue
// en otro sitio. Un reemplazo puede ser N veces más grande que el original (mismo formato y número
// de mips); el port crea entonces la textura del host a ese tamaño.
bool RemasterActive();
bool RemasterDumpOnly();
std::string BuildContentKey(uint64_t content_hash, uint32_t width, uint32_t height,
                            uint32_t mip_count, uint32_t guest_format);
std::shared_ptr<const DdsImageData> FindRemasterTexture(const std::string& content_key, bool* pending = nullptr);
// pending: si no está en memoria, se pide al hilo de carga, se devuelve vacío y *pending = true.
// Carga en memoria todas las texturas HD (hilo de la precarga del disco). false si faltó memoria libre.
bool PreloadRemasterTextures();
// Si ac6_remaster_flight_list tiene una ruta, se anotan ahí las claves usadas en vuelo (para no
// remasterizar texturas del mundo 3D, solo las de los menús).
bool FlightListEnabled();
void NoteTextureBound(const std::string& content_key);

bool LoadDdsFromFile(const std::filesystem::path& path, DdsImageData& out,
                     std::string* error_out = nullptr);
bool WriteDdsToFile(const std::filesystem::path& path, const DdsImageData& data,
                    std::string* error_out = nullptr);
bool WriteDumpMetadata(const std::filesystem::path& path, const TextureDumpMetadata& metadata,
                       std::string* error_out = nullptr);

}  // namespace ac6::textures
