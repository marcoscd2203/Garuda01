/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2013 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 *
 * @modified    Tom Clay, 2026 - Adapted for ReXGlue runtime
 */

#include <rex/filesystem/devices/disc_image_file.h>

#include <algorithm>
#include <chrono>
#include <cstring>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#include <rex/filesystem/devices/disc_image_entry.h>
#include <rex/filesystem/devices/disc_preload.h>
#include <rex/logging.h>

namespace {

// AC6Recomp: la imagen del disco está mapeada en memoria. Copiar de ella resuelve cada fallo de página por
// separado; en un disco mecánico eso son decenas de lecturas pequeñas con búsquedas de por medio, y el hilo
// que lee (el del juego o el que alimenta el audio) se para 70-150 ms: tirones en los menús y cortes del
// audio que va del disco. Se pide antes el rango entero, y un poco más para las lecturas seguidas (música,
// voces y videos), en una sola petición de E/S.
constexpr size_t kReadAhead = size_t(1) << 20;
constexpr size_t kReadAheadMargin = size_t(256) << 10;

void Prefetch(const uint8_t* base, size_t begin, size_t end) {
#if defined(_WIN32)
  using Fn = BOOL(WINAPI*)(HANDLE, ULONG_PTR, PWIN32_MEMORY_RANGE_ENTRY, ULONG);
  static const Fn prefetch = reinterpret_cast<Fn>(
      reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "PrefetchVirtualMemory")));
  if (!prefetch || end <= begin) return;
  constexpr size_t kPage = 4096;
  const uintptr_t first = reinterpret_cast<uintptr_t>(base + begin) & ~uintptr_t(kPage - 1);
  const uintptr_t last = reinterpret_cast<uintptr_t>(base + end);
  WIN32_MEMORY_RANGE_ENTRY range{reinterpret_cast<void*>(first), size_t(last - first)};
  prefetch(GetCurrentProcess(), 1, &range, 0);
#else
  (void)base;
  (void)begin;
  (void)end;
#endif
}

}  // namespace

namespace rex::filesystem {

DiscImageFile::DiscImageFile(uint32_t file_access, DiscImageEntry* entry)
    : File(file_access, entry), entry_(entry) {}

DiscImageFile::~DiscImageFile() = default;

void DiscImageFile::Destroy() {
  delete this;
}

X_STATUS DiscImageFile::ReadSync(std::span<uint8_t> buffer, size_t byte_offset,
                                 size_t* out_bytes_read) {
  if (byte_offset >= entry_->size()) {
    return X_STATUS_END_OF_FILE;
  }
  size_t real_offset = entry_->data_offset() + byte_offset;
  size_t real_length = std::min(buffer.size(), entry_->data_size() - byte_offset);
  const uint8_t* data = entry_->mmap()->data();
  const size_t real_end = real_offset + real_length;
  const auto start = std::chrono::steady_clock::now();
  NoteDiscRead(real_offset, real_length);
  const size_t file_end = entry_->data_offset() + entry_->data_size();
  if (real_offset < prefetched_from_ || std::min(file_end, real_end + kReadAheadMargin) > prefetched_until_) {
    const size_t until = std::min(file_end, real_end + kReadAhead);
    Prefetch(data, real_offset, until);
    prefetched_from_ = real_offset;
    prefetched_until_ = until;
  }
  std::memcpy(buffer.data(), data + real_offset, real_length);
  const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
  if (ms >= 25.0) {
    REXLOG_WARN("AC6 disco: lectura lenta de la imagen, {} KB en {:.0f} ms", real_length >> 10, ms);
  }
  *out_bytes_read = real_length;
  return X_STATUS_SUCCESS;
}

}  // namespace rex::filesystem
