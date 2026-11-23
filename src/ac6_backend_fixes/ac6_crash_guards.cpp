// Protecciones contra dos crashes del propio juego (trabajo propio; los hechos, del análisis de
// GracemeriaRecomp: direcciones y causa, sin su código).
//
// 1. Parte de daños con una unidad ya eliminada. 0x82269248 (informe de daños del gestor de
//    misión) busca las dos unidades del registro de daño ([r4+20] y [r4+5]) con 0x8224C250, que
//    devuelve 0 si la unidad ya no está. En línea el juego se salta el informe en ese caso; sin
//    conexión no lo comprueba y lee [unidad+292] de 0 (crash leyendo 0x124). Aquí se salta igual
//    que en línea. 0x8224C250 es una consulta pura (solo cargas), así que repetirla es inocuo.
//
// 2. Texto del HUD en un idioma europeo. El medidor (0x8224E1F0) y el dibujante (0x8224E878)
//    del texto del HUD reciben la cadena UTF-16 en r4 y buscan cada carácter en la tabla de
//    glifos de la fuente, que tiene una entrada por código < 512: un código mayor lee fuera de
//    la tabla. Con los textos europeos del disco el HUD puede formar una cadena así (en italiano
//    pasa con el piloto automático de la misión 02). Con un idioma europeo se quitan de la
//    cadena los caracteres fuera de la tabla, como el HUD ya omite una letra que su fuente no
//    tiene.

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/ppc.h>

#include <atomic>

REXCVAR_DEFINE_BOOL(ac6_crash_guards, true, "AC6",
                    "Protecciones contra crashes del juego: parte de daños con una unidad ya "
                    "eliminada y caracteres fuera de la fuente del HUD en idiomas europeos");

PPC_EXTERN_FUNC(__imp__rex_sub_82269248);
PPC_EXTERN_FUNC(rex_sub_8224C250);
PPC_EXTERN_FUNC(__imp__rex_sub_8224E1F0);
PPC_EXTERN_FUNC(__imp__rex_sub_8224E878);

namespace {

constexpr uint32_t kLocaleRootPtr = 0x826E4E54;
constexpr uint32_t kLanguageIndexOffset = 0x24474;
constexpr uint32_t kHudGlyphCount = 512;
constexpr uint32_t kMaxHudString = 4096;

void LogOnce(std::atomic<bool>& flag, const char* what) {
  if (!flag.exchange(true)) REXLOG_WARN("AC6 protección: {}", what);
}

uint32_t UnitOf(PPCContext& ctx, uint8_t* base, uint32_t ref) {
  PPCContext probe = ctx;
  probe.r3.u64 = ref;
  probe.r4.u64 = 0;
  rex_sub_8224C250(probe, base);
  return probe.r3.u32;
}

bool EuropeanLanguage(uint8_t* base) {
  const uint32_t root = PPC_LOAD_U32(kLocaleRootPtr);
  if (!root) return false;
  const uint32_t index = PPC_LOAD_U32(root + kLanguageIndexOffset);
  return index >= 2 && index <= 6;
}

// Quita de la cadena UTF-16 (big endian, terminada en 0) los códigos sin glifo.
void StripMissingGlyphs(uint8_t* base, uint32_t str) {
  static std::atomic<bool> logged{false};
  if (!str || !EuropeanLanguage(base)) return;
  uint32_t read = 0, write = 0;
  bool changed = false;
  for (; read < kMaxHudString; ++read) {
    const uint16_t c = PPC_LOAD_U16(str + read * 2);
    if (c == 0) break;
    if (c >= kHudGlyphCount) {
      changed = true;
      continue;
    }
    if (write != read) PPC_STORE_U16(str + write * 2, c);
    ++write;
  }
  if (changed) {
    PPC_STORE_U16(str + write * 2, 0);
    LogOnce(logged, "caracteres sin glifo quitados de un texto del HUD");
  }
}

}  // namespace

PPC_FUNC_IMPL(rex_sub_82269248) {
  PPC_FUNC_PROLOGUE();
  if (REXCVAR_GET(ac6_crash_guards) && PPC_LOAD_U32(ctx.r3.u32 + 608) == 2 && ctx.r4.u32) {
    if (!UnitOf(ctx, base, ctx.r4.u32 + 20) || !UnitOf(ctx, base, ctx.r4.u32 + 5)) {
      static std::atomic<bool> logged{false};
      LogOnce(logged, "parte de daños de una unidad ya eliminada omitido");
      return;
    }
  }
  __imp__rex_sub_82269248(ctx, base);
}

PPC_FUNC_IMPL(rex_sub_8224E1F0) {
  PPC_FUNC_PROLOGUE();
  if (REXCVAR_GET(ac6_crash_guards)) StripMissingGlyphs(base, ctx.r4.u32);
  __imp__rex_sub_8224E1F0(ctx, base);
}

PPC_FUNC_IMPL(rex_sub_8224E878) {
  PPC_FUNC_PROLOGUE();
  if (REXCVAR_GET(ac6_crash_guards)) StripMissingGlyphs(base, ctx.r4.u32);
  __imp__rex_sub_8224E878(ctx, base);
}
