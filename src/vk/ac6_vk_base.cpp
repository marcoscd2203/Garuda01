// AC6 Vulkan, paso 3 (PENDIENTES.md): base del renderer sobre plume (renderbag, MIT) y el traductor
// de shaders XenosRecomp (hedge-dev, MIT). Por ahora, una sonda que comprueba que las dos bibliotecas
// están integradas: crea la interfaz Vulkan de plume y un dispositivo, registra lo que ofrece y lo
// destruye. El renderer se irá reconstruyendo sobre esta base (ac6::vk).

#include "ac6_vk.h"

#include <plume_render_interface.h>

#include "xenos_pch.h"
#include <shader_recompiler.h>

#include <rex/cvar.h>
#include <rex/logging.h>

#include <memory>
#include <string_view>

REXCVAR_DEFINE_BOOL(ac6_vk_probe, false, "AC6/Vulkan",
                    "Sonda de la base del renderer propio: crea un dispositivo con plume y lo registra");

namespace plume {
std::unique_ptr<RenderInterface> CreateVulkanInterface();
}

namespace ac6::vk {

// Referencia al traductor (para enlazarlo ya; se usa de verdad en el paso 10).
using RecompileFn = void (ShaderRecompiler::*)(const uint8_t*, const std::string_view&);
volatile RecompileFn g_xenos_recompile = &ShaderRecompiler::recompile;

void ProbeBase() {
  if (!REXCVAR_GET(ac6_vk_probe)) return;
  auto iface = plume::CreateVulkanInterface();
  if (!iface) {
    REXLOG_ERROR("AC6 VK sonda: plume no pudo crear la interfaz Vulkan");
    return;
  }
  auto device = iface->createDevice();
  if (!device) {
    REXLOG_ERROR("AC6 VK sonda: plume no pudo crear el dispositivo");
    return;
  }
  const auto& d = device->getDescription();
  const auto& c = device->getCapabilities();
  REXLOG_WARN("AC6 VK sonda: plume listo en {} (driver {:X}, {} MB de VRAM); raytracing {}, "
              "posiciones de muestra {}, modos de resolve {}, indexado de descriptores {}, dirección de búfer {}; "
              "XenosRecomp enlazado {}",
              d.name, d.driverVersion, d.dedicatedVideoMemory / (1024 * 1024), c.raytracing,
              c.sampleLocations, c.resolveModes, c.descriptorIndexing, c.bufferDeviceAddress,
              g_xenos_recompile != nullptr ? "sí" : "no");
}

}  // namespace ac6::vk
