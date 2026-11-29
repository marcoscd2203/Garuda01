// AC6Recomp - lectura/escritura protegida de memoria para llvm-mingw. Trabajo propio.
//
// Con clang-cl se usan bloques __try/__except de MSVC. En modo GNU (mingw) clang no atrapa esos fallos, así
// que aquí cada acceso va en una instrucción conocida: si falla con una violación de acceso, un manejador
// de excepciones (al final de la lista, como los __except: los del SDK, que recuperan páginas vigiladas,
// actúan antes) salta a la salida de error y la función devuelve false.
#if defined(__MINGW32__) && defined(__x86_64__)
#include "ac6_safe_access_mingw.h"

#include <windows.h>

extern "C" {
// Win64: rcx = puntero, rdx = salida / valor. Devuelven 1 si bien, 0 si el acceso falló.
bool ac6_probe_read32(const volatile uint32_t* p, uint32_t* out);
bool ac6_probe_write32(volatile uint32_t* p, uint32_t value);
extern char ac6_probe_read32_at[], ac6_probe_read32_fail[];
extern char ac6_probe_write32_at[], ac6_probe_write32_fail[];
}

asm(R"(
  .text
  .globl ac6_probe_read32
  .globl ac6_probe_read32_at
  .globl ac6_probe_read32_fail
ac6_probe_read32:
ac6_probe_read32_at:
  movl (%rcx), %eax
  movl %eax, (%rdx)
  movl $1, %eax
  ret
ac6_probe_read32_fail:
  xorl %eax, %eax
  ret

  .globl ac6_probe_write32
  .globl ac6_probe_write32_at
  .globl ac6_probe_write32_fail
ac6_probe_write32:
ac6_probe_write32_at:
  movl %edx, (%rcx)
  movl $1, %eax
  ret
ac6_probe_write32_fail:
  xorl %eax, %eax
  ret
)");

namespace ac6::safe {
namespace {

LONG CALLBACK Handler(EXCEPTION_POINTERS* info) {
  if (info->ExceptionRecord->ExceptionCode != EXCEPTION_ACCESS_VIOLATION) return EXCEPTION_CONTINUE_SEARCH;
  CONTEXT* c = info->ContextRecord;
  if (c->Rip == reinterpret_cast<DWORD64>(ac6_probe_read32_at)) {
    c->Rip = reinterpret_cast<DWORD64>(ac6_probe_read32_fail);
    return EXCEPTION_CONTINUE_EXECUTION;
  }
  if (c->Rip == reinterpret_cast<DWORD64>(ac6_probe_write32_at)) {
    c->Rip = reinterpret_cast<DWORD64>(ac6_probe_write32_fail);
    return EXCEPTION_CONTINUE_EXECUTION;
  }
  return EXCEPTION_CONTINUE_SEARCH;
}

void EnsureHandler() {
  static const PVOID handle = AddVectoredExceptionHandler(0, Handler);
  (void)handle;
}

}  // namespace

bool ReadU32(const uint32_t* p, uint32_t* out) noexcept {
  EnsureHandler();
  return ac6_probe_read32(p, out);
}

bool WriteU32(uint32_t* p, uint32_t value) noexcept {
  EnsureHandler();
  return ac6_probe_write32(p, value);
}

}  // namespace ac6::safe
#endif
