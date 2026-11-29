// AC6Recomp - compatibilidad para compilar con llvm-mingw (clang + libc++, todo libre). Trabajo propio.
//
// Se incluye solo en la compilación con mingw (CMake: -include). libc++ aún no trae
// std::move_only_function ni std::chrono::clock_cast/clock_time_conversion de C++20; aquí hay
// versiones mínimas con el mismo uso que hace el SDK. Con MSVC STL (la compilación normal) no se usa.
#pragma once

#if defined(__cplusplus)
#include <version>  // define _LIBCPP_VERSION y las macros de funciones de la biblioteca
#endif

#if defined(__cplusplus) && defined(_LIBCPP_VERSION)

#include <chrono>
#include <cstddef>
#include <functional>
#include <memory>
#include <type_traits>
#include <utility>

#if !defined(__cpp_lib_move_only_function)
namespace rex::compat {

template <class>
class move_only_function;

template <class R, class... Args>
class move_only_function<R(Args...)> {
  struct Base {
    virtual ~Base() = default;
    virtual R Call(Args&&... args) = 0;
  };
  template <class F>
  struct Impl final : Base {
    F f;
    explicit Impl(F&& fn) : f(std::move(fn)) {}
    R Call(Args&&... args) override { return std::invoke(f, std::forward<Args>(args)...); }
  };
  std::unique_ptr<Base> impl_;

 public:
  move_only_function() noexcept = default;
  move_only_function(std::nullptr_t) noexcept {}
  move_only_function(move_only_function&&) noexcept = default;
  move_only_function& operator=(move_only_function&&) noexcept = default;
  move_only_function(const move_only_function&) = delete;
  move_only_function& operator=(const move_only_function&) = delete;
  move_only_function& operator=(std::nullptr_t) noexcept {
    impl_.reset();
    return *this;
  }

  template <class F, class D = std::decay_t<F>,
            class = std::enable_if_t<!std::is_same_v<D, move_only_function> &&
                                     !std::is_same_v<D, std::nullptr_t> &&
                                     std::is_invocable_r_v<R, D&, Args...>>>
  move_only_function(F&& f) {
    if constexpr (std::is_pointer_v<D> || std::is_member_pointer_v<D>) {
      if (!f) return;
    }
    impl_ = std::make_unique<Impl<D>>(D(std::forward<F>(f)));
  }

  explicit operator bool() const noexcept { return impl_ != nullptr; }
  R operator()(Args... args) { return impl_->Call(std::forward<Args>(args)...); }
  R operator()(Args... args) const { return impl_->Call(std::forward<Args>(args)...); }
  friend bool operator==(const move_only_function& f, std::nullptr_t) noexcept { return !f; }
};

}  // namespace rex::compat

namespace std {
using ::rex::compat::move_only_function;
}
#endif  // __cpp_lib_move_only_function

// libc++ no tiene clock_cast: versión directa (de un reloj a otro con una especialización de
// clock_time_conversion, o el mismo reloj), que es lo que usa el SDK.
#if !defined(_LIBCPP_HAS_CLOCK_CAST) && !defined(REX_COMPAT_NO_CLOCK_CAST)
namespace std::chrono {

template <class Dest, class Source>
struct clock_time_conversion {};

template <class Clock>
struct clock_time_conversion<Clock, Clock> {
  template <class Duration>
  time_point<Clock, Duration> operator()(const time_point<Clock, Duration>& t) const {
    return t;
  }
};

template <class Dest, class Source, class Duration>
auto clock_cast(const time_point<Source, Duration>& t)
    -> decltype(clock_time_conversion<Dest, Source>{}(t)) {
  return clock_time_conversion<Dest, Source>{}(t);
}

}  // namespace std::chrono
#endif

#endif  // __cplusplus && _LIBCPP_VERSION
