// AC6Recomp - ver rex/ui/ac6_frame_tap.h. Versión sin D3D12: los cuadros llegan ya en memoria (Push, desde la
// composición Vulkan). La de D3D12 (d3d12/ac6_frame_tap.cpp) también los copiaba de una textura de la GPU.
// Código propio.
#include <rex/ui/ac6_frame_tap.h>

#include <chrono>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <mutex>
#include <vector>

namespace rex::ui::ac6_tap {
namespace {

constexpr int kSlots = 6;

struct Slot {
  Frame frame;
  bool busy = false;
  std::vector<uint8_t> cpu;
};

std::mutex g_mutex;
std::condition_variable g_cv;
Slot g_slots[kSlots];
std::deque<int> g_queue;
std::atomic<uint64_t> g_dropped{0};

}  // namespace

void Push(const uint8_t* pixels, uint32_t width, uint32_t height, uint32_t pitch, bool rgba8, int64_t time_us,
          uint64_t movie_tag) {
  if (!enabled.load(std::memory_order_acquire) || !pixels || !width || !height) return;
  std::lock_guard lock(g_mutex);
  int index = -1;
  for (int i = 0; i < kSlots && index < 0; ++i) {
    if (!g_slots[i].busy) index = i;
  }
  if (index < 0) {
    g_dropped.fetch_add(1, std::memory_order_relaxed);
    return;
  }
  Slot& s = g_slots[index];
  s.cpu.resize(size_t(pitch) * height);
  std::memcpy(s.cpu.data(), pixels, s.cpu.size());
  s.busy = true;
  s.frame.pixels = s.cpu.data();
  s.frame.rgba8 = rgba8;
  s.frame.width = width;
  s.frame.height = height;
  s.frame.pitch = pitch;
  s.frame.time_us = time_us;
  s.frame.slot = index;
  s.frame.movie_tag = movie_tag;
  g_queue.push_back(index);
  g_cv.notify_one();
}

bool Next(Frame& out, uint32_t timeout_ms) {
  std::unique_lock lock(g_mutex);
  if (!g_cv.wait_for(lock, std::chrono::milliseconds(timeout_ms), [] { return !g_queue.empty(); })) return false;
  // Un solo consumidor: el hueco sigue ocupado hasta Release.
  const int index = g_queue.front();
  g_queue.pop_front();
  out = g_slots[index].frame;
  return true;
}

void Release(int slot) {
  std::lock_guard lock(g_mutex);
  if (slot >= 0 && slot < kSlots) g_slots[slot].busy = false;
}

uint64_t Dropped() { return g_dropped.load(std::memory_order_relaxed); }

void Reset() {
  std::lock_guard lock(g_mutex);
  for (int i : g_queue) g_slots[i].busy = false;
  g_queue.clear();
  g_dropped.store(0, std::memory_order_relaxed);
}

void Shutdown() {
  enabled.store(false);
  std::lock_guard lock(g_mutex);
  g_queue.clear();
  for (Slot& s : g_slots) s = Slot{};
}

}  // namespace rex::ui::ac6_tap
