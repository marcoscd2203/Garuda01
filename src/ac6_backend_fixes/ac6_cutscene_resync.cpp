// Entradas de los dos gestores de cinemáticas del juego.
#include <rex/ppc.h>

PPC_EXTERN_FUNC(__imp__rex_sub_82184460);  // CAce6DemoManager::Exec (DD)
PPC_EXTERN_FUNC(__imp__rex_sub_821856F8);  // CX360DemoManagerEM::Exec (EM)

namespace ac6 {
void CutsceneExec(PPCContext& ctx, uint8_t* base, void (*original)(PPCContext&, uint8_t*), bool em);
}

PPC_FUNC_IMPL(rex_sub_82184460) {
  PPC_FUNC_PROLOGUE();
  ac6::CutsceneExec(ctx, base, __imp__rex_sub_82184460, false);
}

PPC_FUNC_IMPL(rex_sub_821856F8) {
  PPC_FUNC_PROLOGUE();
  ac6::CutsceneExec(ctx, base, __imp__rex_sub_821856F8, true);
}
