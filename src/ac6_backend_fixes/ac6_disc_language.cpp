// Textos europeos del disco de EE. UU. (trabajo propio a partir de un análisis del
// ejecutable; idea documentada por GracemeriaRecomp, sin usar su código).
//
// El disco NA trae los bloques de texto de la edición europea, pero la rutina de
// configuración regional (0x821BABB8) solo deja el índice de idioma en 0 (japonés)
// o 1 (inglés), guardado en [0x826E4E54] + 0x24474. El cargador de textos
// (0x821BB180) pide el bloque 2 + (índice != 0) a 0x821D1E38. Los bloques que hay:
// 2 japonés, 3 inglés EE. UU., 4 inglés Europa, 5 alemán, 6 italiano, 7 francés,
// 8 español (España). El resto del juego (tablas de salto de la edición europea)
// trata el índice 0..6 como bloque - 2.
//
// Con ac6_disc_text_language se pone el índice del idioma elegido al salir de
// 0x821BABB8 y se cambia el bloque que pide el cargador (llamada desde 0x821BB1E8).
// Solo cambia el texto: voces y cinemáticas siguen en inglés.

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/ppc.h>

#include <atomic>
#include <cctype>
#include <string>

REXCVAR_DEFINE_STRING(ac6_disc_text_language, "", "AC6/Idioma",
                      "Texto europeo del disco: spanish (España), german, french, italian, "
                      "english_eu. Vacío = el del juego. Sustituye a la traducción propia");
REXCVAR_DEFINE_INT32(ac6_text_bundle, -1, "AC6/Idioma",
                     "Diagnóstico: bloque de texto a cargar (2..8); -1 = automático");

PPC_EXTERN_FUNC(__imp__rex_sub_821BABB8);
PPC_EXTERN_FUNC(__imp__rex_sub_821D1E38);

namespace {

constexpr uint32_t kLocaleRootPtr = 0x826E4E54;
constexpr uint32_t kLanguageIndexOffset = 0x24474;
constexpr uint32_t kTextLoaderReturn = 0x821BB1EC;

int DiscTextBundle() {
  const int forced = REXCVAR_GET(ac6_text_bundle);
  if (forced >= 2 && forced <= 8) return forced;
  std::string name = REXCVAR_GET(ac6_disc_text_language);
  for (char& c : name) c = char(std::tolower(uint8_t(c)));
  if (name == "spanish" || name == "es" || name == "es-es") return 8;
  if (name == "german" || name == "de") return 5;
  if (name == "french" || name == "fr") return 7;
  if (name == "italian" || name == "it") return 6;
  if (name == "english_eu" || name == "en-gb") return 4;
  return -1;
}

}  // namespace

PPC_FUNC_IMPL(rex_sub_821BABB8) {
  PPC_FUNC_PROLOGUE();
  __imp__rex_sub_821BABB8(ctx, base);
  const int bundle = DiscTextBundle();
  if (bundle < 4) return;
  const uint32_t root = PPC_LOAD_U32(kLocaleRootPtr);
  if (!root) return;
  PPC_STORE_U32(root + kLanguageIndexOffset, uint32_t(bundle - 2));
  REXLOG_WARN("AC6: índice de idioma {} (bloque de texto {})", bundle - 2, bundle);
}

PPC_FUNC_IMPL(rex_sub_821D1E38) {
  PPC_FUNC_PROLOGUE();
  if (ctx.lr == kTextLoaderReturn) {
    const int bundle = DiscTextBundle();
    if (bundle >= 2) {
      static std::atomic<bool> logged{false};
      if (!logged.exchange(true))
        REXLOG_WARN("AC6: bloque de texto {} en vez de {}", bundle, ctx.r4.u32);
      ctx.r4.u64 = uint64_t(bundle);
    }
  }
  __imp__rex_sub_821D1E38(ctx, base);
}
