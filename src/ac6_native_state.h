#pragma once
// Renderer nativo, fase 4a (trabajo propio): estado de cada draw leído del dispositivo D3D del
// juego, sin PM4. La disposición sale del censo de la fase 3 (documentos/PLAN-FUNCIONES.md):
// bloques de la sombra de registros, constantes ALU y constantes de fetch.
//
// ac6_native_verify compara en vivo, draw a draw, los registros reconstruidos desde el
// dispositivo con los del procesador de comandos y registra el porcentaje idéntico.

#include <cstdint>

namespace ac6::native {

struct RegBlock {
  uint32_t first;   // primer registro
  uint32_t count;   // registros seguidos
  uint32_t offset;  // desplazamiento en el dispositivo
};

// Sombra de registros de contexto del dispositivo.
inline constexpr RegBlock kRegBlocks[] = {
    {0x2000, 16, 0x2880}, {0x2080, 3, 0x28C0},  {0x2100, 21, 0x28CC}, {0x2180, 5, 0x2920},
    {0x2200, 12, 0x2934}, {0x2280, 21, 0x2964}, {0x2300, 38, 0x29B8}, {0x2380, 8, 0x2A50},
};
// Constantes ALU (VS c0-c255 y PS c0-c255) y de fetch (32 x 6 palabras).
inline constexpr RegBlock kAluConstants{0x4000, 0x800, 0x0780};
inline constexpr RegBlock kFetchConstants{0x4800, 0xC0, 0x0480};

// Campos del dispositivo (punteros invitados).
inline constexpr uint32_t kDevIndexBuffer = 0x308C;
inline constexpr uint32_t kDevRenderTargets = 0x3090;  // 4 x D3DSurface*
inline constexpr uint32_t kDevDepthStencil = 0x30A0;
inline constexpr uint32_t kDevPixelShader = 0x318C;
inline constexpr uint32_t kDevVertexShader = 0x3190;

// Constantes literales de un objeto shader (las carga 0x821ED020 con LOAD_ALU_CONSTANT al
// enlazar el shader). Cabecera H del microcódigo: la tabla empieza en T + 20 con
// T = H + [H+20], ocupa [T+16] bytes y cada entrada es {u16 vec4 de destino (PS desde 256),
// u16 palabras, u32 desplazamiento desde la base}. VS: H = objeto + 872, base = [objeto+32].
// PS: H = objeto + 40, base = [objeto+24].
inline constexpr uint32_t kVsHeader = 872, kVsLiteralBase = 32;
inline constexpr uint32_t kPsHeader = 40, kPsLiteralBase = 24;

// D3DSurface: SURFACE_INFO en +0x18 y COLOR_INFO (color) o DEPTH_INFO (profundidad) en +0x1C.
inline constexpr uint32_t kSurfaceInfo = 0x18, kSurfaceEdramInfo = 0x1C;
// D3DTexture: constante de fetch en +0x1C; su palabra 1 (+0x20) lleva la base (bits 12-31).
inline constexpr uint32_t kTextureBase = 0x20;
// D3DIndexBuffer: dirección de los datos en +0x18.
inline constexpr uint32_t kIndexBufferData = 0x18;
// Dirección virtual de la GPU -> física, como la escribe D3D en los paquetes: las direcciones
// desde 0xE0000000 llevan 4 KB más.
inline constexpr uint32_t GpuPhysical(uint32_t va) {
  return (va & 0x1FFFFFFF) + (((va >> 20) + 0x200) & 0x1000);
}

// Registros que el CP tiene distintos por cosas ajenas al estado del dispositivo: el
// desplazamiento de ventana y el scissor por bandas del tiling predicado (0x2080-0x2082) y el
// desplazamiento de índices del paquete de draw (0x2102).
inline bool VerifyExcluded(uint32_t reg) {
  return (reg >= 0x2080 && reg <= 0x2082) || reg == 0x2102;
}
// Zona de las constantes literales de los shaders (VS y PS c240-c255). Las que el shader actual
// no pone se quedan del shader anterior y no se usan: la verificación no las compara.
inline bool ShaderLiteral(uint32_t reg) {
  return (reg >= 0x43C0 && reg <= 0x43FF) || (reg >= 0x47C0 && reg <= 0x47FF);
}

inline constexpr uint32_t kBlockRegisterCount = [] {
  uint32_t n = 0;
  for (const RegBlock& b : kRegBlocks) n += b.count;
  return n;
}();
// Posición de una constante ALU en el orden de ForEachMappedRegister.
inline constexpr uint32_t AluPosition(uint32_t reg) { return kBlockRegisterCount + (reg - 0x4000); }

template <class F>
void ForEachMappedRegister(F&& f) {
  for (const RegBlock& b : kRegBlocks)
    for (uint32_t i = 0; i < b.count; ++i) f(b.first + i, b.offset + 4 * i);
  for (uint32_t i = 0; i < kAluConstants.count; ++i)
    f(kAluConstants.first + i, kAluConstants.offset + 4 * i);
  for (uint32_t i = 0; i < kFetchConstants.count; ++i)
    f(kFetchConstants.first + i, kFetchConstants.offset + 4 * i);
}

// Lado del juego: tras cada draw (d3d_hooks.cpp).
// prim = tipo de primitiva; start = primer índice (solo con índices).
void OnGuestDraw(uint32_t device, uint32_t prim, bool indexed, uint32_t start, uint32_t count,
                 const uint8_t* base);
// Lado del CP: en cada draw que no es copia (command_processor.cpp). values = registros;
// bin_select = banda del tiling predicado (0xFFFFFFFF fuera del tiling).
// Resolve del juego (EDRAM -> textura): tras D3DDevice_Resolve (d3d_hooks.cpp).
void OnGuestResolve(uint32_t device, uint32_t flags, uint32_t dest_texture, const uint8_t* base);
// Copia del CP (RB_MODECONTROL = copia): registros de esa copia.
void OnCpCopy(const uint32_t* values);
// index_base = dirección física de los índices (0 sin índices); index_size = 2 o 4.
void OnCpDraw(uint32_t prim, uint32_t count, uint32_t index_base, uint32_t index_size,
              const uint32_t* values, uint64_t bin_select);

// Fase 4c.2 (ac6_native_surfaces.cpp, cvar ac6_native_shadow): modelo de superficies por
// D3DSurface. Draw tras el draw del juego; Clear antes de llamar a D3D; Resolve tras él.
void ShadowOnDraw(uint32_t device, const uint8_t* base);
void ShadowOnClear(uint32_t device, uint32_t rect_count, uint32_t flags, const uint8_t* base);
void ShadowOnResolve(uint32_t device, uint32_t flags, const uint8_t* base);

}  // namespace ac6::native
