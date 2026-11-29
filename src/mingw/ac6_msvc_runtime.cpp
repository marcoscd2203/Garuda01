// AC6Recomp - runtime de MSVC para bibliotecas precompiladas con MSVC (DLSS nvsdk_ngx_d.lib, FidelityFX) al
// enlazar con llvm-mingw. Trabajo propio. Versiones equivalentes con los mismos nombres: operator new/delete,
// cookie de seguridad (/GS), estáticos locales con hilos (_Init_thread_*), _fltused y los errores de std (que
// cierran el juego, como haría una excepción no atrapada). CMake la enlaza en todos los programas con MINGW.
#if defined(__MINGW32__)
#include <windows.h>

#include <climits>
#include <cstdint>
#include <cstdlib>
#include <new>

// ---- runtime de MSVC para nvsdk_ngx_d.lib ----
extern "C" {

int _fltused = 0x9875;

uint64_t __security_cookie = 0x00002B992DDFA232ull;

void __security_check_cookie(uint64_t cookie) {
  if (cookie != __security_cookie) __fastfail(2);  // FAST_FAIL_STACK_COOKIE_CHECK_FAILURE
}

// Manejadores de excepciones de las funciones con /GS: no atrapan nada, la búsqueda sigue.
EXCEPTION_DISPOSITION __GSHandlerCheck(EXCEPTION_RECORD*, void*, CONTEXT*, void*) {
  return ExceptionContinueSearch;
}
EXCEPTION_DISPOSITION __GSHandlerCheck_EH(EXCEPTION_RECORD*, void*, CONTEXT*, void*) {
  return ExceptionContinueSearch;
}

// Estáticos locales con hilos (mismo protocolo que el CRT de MSVC: 0 = sin iniciar, -1 = iniciándose,
// otro = época en que se terminó).
__thread int _Init_thread_epoch = INT_MIN;
static int g_init_global_epoch = INT_MIN;
static SRWLOCK g_init_lock = SRWLOCK_INIT;
static CONDITION_VARIABLE g_init_cv = CONDITION_VARIABLE_INIT;

void _Init_thread_header(int* once) {
  AcquireSRWLockExclusive(&g_init_lock);
  if (*once == 0) {
    *once = -1;
  } else {
    while (*once == -1) {
      SleepConditionVariableSRW(&g_init_cv, &g_init_lock, INFINITE, 0);
      if (*once == 0) {  // el que lo iniciaba abortó: lo intenta este hilo
        *once = -1;
        ReleaseSRWLockExclusive(&g_init_lock);
        return;
      }
    }
    _Init_thread_epoch = g_init_global_epoch;
  }
  ReleaseSRWLockExclusive(&g_init_lock);
}

void _Init_thread_footer(int* once) {
  AcquireSRWLockExclusive(&g_init_lock);
  ++g_init_global_epoch;
  *once = g_init_global_epoch;
  _Init_thread_epoch = g_init_global_epoch;
  ReleaseSRWLockExclusive(&g_init_lock);
  WakeAllConditionVariable(&g_init_cv);
}

void _Init_thread_abort(int* once) {
  AcquireSRWLockExclusive(&g_init_lock);
  *once = 0;
  ReleaseSRWLockExclusive(&g_init_lock);
  WakeAllConditionVariable(&g_init_cv);
}

// Nombres decorados de MSVC.
void* ac6_msvc_new(size_t n) __asm__("??2@YAPEAX_K@Z");
void* ac6_msvc_new(size_t n) { return ::operator new(n); }
void ac6_msvc_delete(void* p) __asm__("??3@YAXPEAX@Z");
void ac6_msvc_delete(void* p) { ::operator delete(p); }
void ac6_msvc_delete_sized(void* p, size_t) __asm__("??3@YAXPEAX_K@Z");
void ac6_msvc_delete_sized(void* p, size_t) { ::operator delete(p); }

[[noreturn]] void ac6_msvc_xbad_alloc() __asm__("?_Xbad_alloc@std@@YAXXZ");
[[noreturn]] void ac6_msvc_xbad_alloc() { std::abort(); }
[[noreturn]] void ac6_msvc_xlength_error(const char*) __asm__("?_Xlength_error@std@@YAXPEBD@Z");
[[noreturn]] void ac6_msvc_xlength_error(const char*) { std::abort(); }
// La biblioteca las llama como importadas de una DLL (__imp_...): punteros a las de arriba.
extern void* const ac6_imp_xbad_alloc __asm__("__imp_?_Xbad_alloc@std@@YAXXZ") = (void*)&ac6_msvc_xbad_alloc;
extern void* const ac6_imp_xlength_error __asm__("__imp_?_Xlength_error@std@@YAXPEBD@Z") =
    (void*)&ac6_msvc_xlength_error;

}  // extern "C"
#endif
