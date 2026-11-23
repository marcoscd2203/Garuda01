#pragma once
// AC6Recomp: cabecera común de XenosRecomp (hedge-dev, MIT; ver thirdparty/xenosrecomp/LICENSE.md)
// para compilar su traductor como biblioteca dentro del juego. Es su pch.h sin lo que solo usa la
// herramienta de línea de órdenes (smol-v, zstd, std::execution, DXC).

#include <bit>
#include <cassert>
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <type_traits>
#include <unordered_map>

#include <fmt/core.h>
#include <xxhash.h>

template <typename T>
static T byteSwap(T value) {
  if constexpr (sizeof(T) == 1)
    return value;
  else if constexpr (sizeof(T) == 2)
    return static_cast<T>(__builtin_bswap16(static_cast<uint16_t>(value)));
  else if constexpr (sizeof(T) == 4)
    return static_cast<T>(__builtin_bswap32(static_cast<uint32_t>(value)));
  else if constexpr (sizeof(T) == 8)
    return static_cast<T>(__builtin_bswap64(static_cast<uint64_t>(value)));
  assert(false && "Unexpected byte size.");
  return value;
}

template <typename T>
struct be {
  T value;
  T get() const {
    if constexpr (std::is_enum_v<T>)
      return T(byteSwap(std::underlying_type_t<T>(value)));
    else
      return byteSwap(value);
  }
  operator T() const { return get(); }
};
