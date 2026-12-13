#pragma once
// AC6 Vulkan: iconos de botones según el mando (Xbox 360 original, Xbox Series, PlayStation, Switch).
//
// Los iconos propios están en `glifos/<estilo>/<clave de contenido>.dds` junto al ejecutable (la misma clave que
// los volcados y la remasterización). El estilo sale de la opción ac6_pad_glyphs: «auto» sigue al último mando
// usado (familia que da el driver SDL); el resto lo fija. «xbox360» deja los iconos del juego.
#include <cstdint>
#include <memory>

#include "ac6_vk_remaster.h"

namespace ac6::vk::glyphs {

// Número que cambia cada vez que cambia el estilo efectivo (empieza en 1). Barato: se puede llamar por textura.
uint32_t Generation();
// Estilo efectivo: 0 Xbox 360 (original), 1 Xbox Series, 2 PlayStation, 3 Switch.
int ActiveStyle();
// ¿Es uno de los iconos que algún estilo sustituye? (por la huella de contenido de la textura original)
bool IsGlyph(uint64_t content_hash);
// Icono del estilo actual para esa textura, o vacío (estilo original o sin icono propio).
std::shared_ptr<const remaster::Image> Find(uint64_t content_hash, uint32_t width, uint32_t height, uint32_t mips,
                                            uint32_t guest_format);

}  // namespace ac6::vk::glyphs
