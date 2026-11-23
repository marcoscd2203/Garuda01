// Hangar a cuadro completo (trabajo propio; los hechos, del análisis de GracemeriaRecomp:
// direcciones y comportamiento, sin su código; comprobados en nuestro código generado).
//
// En la consola el hangar va a 60 FPS, pero su vista 3D se refresca cada dos cuadros (30 Hz):
// - La actualización del hangar (0x82146D58) invierte cada cuadro un conmutador en
//   [mgr+0x1D6FC] y solo mueve la escena (modelo, cámara) cuando vale 0, con el tiempo
//   acumulado de los dos cuadros.
// - El dibujo (0x821498B8) hace media imagen por cuadro según el mismo conmutador: con 0, los
//   mapas de sombra y el entorno, y al final muestra la imagen que acabó la pasada anterior; con
//   1, el avión y sus sombras, y cierra la imagen.
// Con ac6_hangar_full_rate, la escena se actualiza en cada cuadro con el tiempo de ese cuadro, y
// cada cuadro dibuja las dos pasadas seguidas (la primera sin su final). El conmutador sigue
// alternando como en la consola: la sombra del suelo lo necesita.

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/ppc.h>

#include <atomic>

REXCVAR_DEFINE_BOOL(ac6_hangar_full_rate, true, "AC6",
                    "Hangar fluido: la vista 3D del hangar se actualiza y se dibuja en cada "
                    "cuadro (en la consola, cada dos)");

PPC_EXTERN_FUNC(__imp__rex_sub_821498B8);

namespace {
constexpr uint32_t kHangarToggle = 0x1D6FC;  // [mgr+0x20000-10500]
thread_local bool t_skip_tail = false;

void LogOnce() {
  static std::atomic<bool> logged{false};
  if (!logged.exchange(true)) REXLOG_WARN("AC6 hangar: vista 3D a cuadro completo");
}
}  // namespace

void ac6HangarUpdateHookA(PPCRegister& r11) {
  if (REXCVAR_GET(ac6_hangar_full_rate)) r11.u64 = 0;
}
void ac6HangarUpdateHookB(PPCRegister& r11) {
  if (REXCVAR_GET(ac6_hangar_full_rate)) r11.u64 = 0;
}
bool ac6HangarDrawTailHook() { return t_skip_tail; }

PPC_FUNC_IMPL(rex_sub_821498B8) {
  PPC_FUNC_PROLOGUE();
  if (!REXCVAR_GET(ac6_hangar_full_rate) || !ctx.r3.u32) {
    __imp__rex_sub_821498B8(ctx, base);
    return;
  }
  LogOnce();
  const uint32_t toggle = ctx.r3.u32 + kHangarToggle;
  const uint32_t saved = PPC_LOAD_U32(toggle);
  const PPCContext entry = ctx;
  PPC_STORE_U32(toggle, 0);
  t_skip_tail = true;
  __imp__rex_sub_821498B8(ctx, base);
  t_skip_tail = false;
  ctx = entry;
  PPC_STORE_U32(toggle, 1);
  __imp__rex_sub_821498B8(ctx, base);
  PPC_STORE_U32(toggle, saved);
}
