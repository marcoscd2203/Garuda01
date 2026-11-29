// AC6Recomp - piezas para enlazar con llvm-mingw (todo libre, sin bibliotecas de Microsoft). Trabajo propio.
//
// 1) La biblioteca estática de DLSS (nvsdk_ngx_d.lib, del SDK de NVIDIA) está compilada con MSVC y llama a
//    unas pocas funciones del runtime de MSVC. Aquí van versiones equivalentes con los mismos nombres:
//    operator new/delete, cookie de seguridad (/GS), estáticos locales con hilos (_Init_thread_*), _fltused
//    y los errores de std (que cierran el juego, como haría una excepción no atrapada).
// 2) Los GUID de las interfaces de DXC/DxbcConverter: sus cabeceras usan __declspec(uuid), que en modo GNU
//    no cuenta; mingw-w64 los necesita con __CRT_UUID_DECL.
#if defined(__MINGW32__)
#include <windows.h>
#include <unknwn.h>

#include <climits>
#include <cstdint>
#include <cstdlib>
#include <new>

#include <dxcapi.h>
#include "DxbcConverter.h"

// Especializaciones (no inline) de __mingw_uuidof<T>(), que es lo que buscan los demás archivos.
#define AC6_UUID(T, ...) \
  template <> const GUID& __mingw_uuidof<T>() { \
    static const GUID g = {__VA_ARGS__}; \
    return g; \
  }
AC6_UUID(IDxcBlob, 0x8BA5FB08, 0x5195, 0x40e2, {0xAC, 0x58, 0x0D, 0x98, 0x9C, 0x3A, 0x01, 0x02})
AC6_UUID(IDxcBlobUtf8, 0x3DA636C9, 0xBA71, 0x4024, {0xA3, 0x01, 0x30, 0xCB, 0xF1, 0x25, 0x30, 0x5B})
AC6_UUID(IDxcCompiler, 0x8c210bf3, 0x011f, 0x4422, {0x8d, 0x70, 0x6f, 0x9a, 0xcb, 0x8d, 0xb6, 0x17})
AC6_UUID(IDxcCompiler3, 0x228B4687, 0x5A6A, 0x4730, {0x90, 0x0C, 0x97, 0x02, 0xB2, 0x20, 0x3F, 0x54})
AC6_UUID(IDxcResult, 0x58346CDA, 0xDDE7, 0x4497, {0x94, 0x61, 0x6F, 0x87, 0xAF, 0x5E, 0x06, 0x59})
AC6_UUID(IDxcUtils, 0x4605C4CB, 0x2019, 0x492A, {0xAD, 0xA4, 0x65, 0xF2, 0x0B, 0xB7, 0xD6, 0x7F})
AC6_UUID(IDxbcConverter, 0x5F956ED5, 0x78D1, 0x4B15, {0x82, 0x47, 0xF7, 0x18, 0x76, 0x14, 0xA0, 0x41})
#undef AC6_UUID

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
