#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/ppc.h>

REXCVAR_DEFINE_BOOL(ac6_skip_intro, false, "AC6/Enhancements",
                    "Skip the startup logos and movie and go to the Press START screen.");

PPC_EXTERN_FUNC(__imp__rex_sub_82197018);
PPC_EXTERN_FUNC(rex_sub_821B55A0);
PPC_EXTERN_FUNC(sub_821B5E58);

PPC_FUNC_IMPL(rex_sub_82197018) {
  PPC_FUNC_PROLOGUE();

  constexpr uint32_t kStartupTaskVtable = 0x82065444;
  constexpr uint32_t kTaskStateOffset = 12;
  constexpr uint32_t kSequenceRunning = 1;
  constexpr uint32_t kSequenceCallbackOffset = 616;

  const uint32_t task = ctx.r3.u32;
  if (REXCVAR_GET(ac6_skip_intro) && PPC_LOAD_U32(task) == kStartupTaskVtable &&
      PPC_LOAD_U32(task + kTaskStateOffset) == kSequenceRunning) {
    // The running state is reached after the menu assets and startup sequence are ready.
    // Finish the logo sequence through its own callback, then select the title
    // task through the opening movie's completion callback. The task manager still
    // handles the transition and initializes the title screen normally.
    const auto return_address = ctx.lr;
    ctx.r3.u64 = task + kSequenceCallbackOffset;
    rex_sub_821B55A0(ctx, base);
    sub_821B5E58(ctx, base);
    ctx.r3.u64 = task;
    ctx.lr = return_address;
    REXLOG_INFO("AC6: skipped startup intro");
  }

  __imp__rex_sub_82197018(ctx, base);
}
