// AC6Recomp - interbloqueo intermitente en los menús (01/12/2026).
//
// rex_sub_82345CE0 es una "variable de condición" del juego: estructura {mutante +0, evento +4, valor u64 +16}.
// Bloquea el mutante y, mientras el valor no sea el pedido, hace SignalObjectAndWait(mutante, evento, INFINITE)
// y vuelve a bloquear. rex_sub_82345C88 escribe el valor bajo el mutante y hace SetEvent. El evento es de
// reinicio automático (CreateEvent con bManualReset = 0) y lo esperan DOS hilos con valores distintos: el
// principal (8233A610 pone 1 y 8233A620 espera el 0) y un trabajador (8233A890 espera el 1, trabaja y pone 0).
//
// En la consola NtSignalAndWaitForSingleObjectEx es atómico: el trabajador ya está en la cola del evento al
// soltar el mutante, así que el SetEvent del principal le llega a él. En Windows SignalObjectAndWait no lo
// garantiza (lo dice su documentación): si el trabajador suelta el mutante pero aún no espera, el principal
// pone 1, hace SetEvent (nadie espera: queda activo), ve que el valor no es 0 y se pone a esperar... y se lleva
// él su propio aviso. El trabajador espera para siempre y el principal también: el juego deja de presentar
// cuadros (visto tras pulsar START en el título; volcado de pilas en registros/prueba-20261201-214711).
//
// Arreglo: la misma función, pero cada espera al evento dura como mucho 4 ms; al vencer, vuelve a bloquear y
// a mirar el valor, como tras un aviso. Un aviso perdido cuesta como mucho 4 ms en vez de colgar el juego; con
// los avisos normales no cambia nada (el evento despierta antes).

#include <rex/ppc.h>

PPC_EXTERN_FUNC(rex_sub_821F4128);  // WaitForSingleObject(handle r3, ms r4)
PPC_EXTERN_FUNC(rex_sub_821F5868);  // SignalObjectAndWait(señal r3, espera r4, ms r5, alertable r6)
PPC_EXTERN_FUNC(rex_sub_82390C10);  // ReleaseMutex(r3)

PPC_FUNC_IMPL(rex_sub_82345CE0) {
  PPC_FUNC_PROLOGUE();
  constexpr uint32_t kWaitMs = 4;
  const uint32_t cond = ctx.r3.u32;
  const uint64_t wanted = ctx.r4.u64;
  for (;;) {
    ctx.r3.u64 = PPC_LOAD_U32(cond + 0);
    ctx.r4.s64 = -1;
    rex_sub_821F4128(ctx, base);
    if (PPC_LOAD_U64(cond + 16) == wanted) break;
    ctx.r3.u64 = PPC_LOAD_U32(cond + 0);
    ctx.r4.u64 = PPC_LOAD_U32(cond + 4);
    ctx.r5.u64 = kWaitMs;
    ctx.r6.u64 = 0;
    rex_sub_821F5868(ctx, base);
  }
  ctx.r3.u64 = PPC_LOAD_U32(cond + 0);
  rex_sub_82390C10(ctx, base);
}
