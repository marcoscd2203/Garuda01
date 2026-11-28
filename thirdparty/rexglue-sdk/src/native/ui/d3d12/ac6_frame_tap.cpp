// AC6Recomp - ver rex/ui/ac6_frame_tap.h.
#include "ac6_frame_tap_d3d12.h"

#include <native/ui/d3d12/d3d12_util.h>
#include <rex/ui/ac6_frame_tap.h>

#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <cstring>
#include <utility>
#include <vector>

#include <wrl/client.h>

namespace rex::ui::ac6_tap {
namespace {

using Microsoft::WRL::ComPtr;

constexpr int kSlots = 6;

struct Slot {
  ComPtr<ID3D12CommandAllocator> allocator;
  ComPtr<ID3D12GraphicsCommandList> list;
  ComPtr<ID3D12Resource> buffer;
  ComPtr<ID3D12Resource> source;  // vive hasta que la GPU termina la copia
  uint64_t size = 0;
  uint64_t fence_value = 0;
  void* mapped = nullptr;
  Frame frame;
  bool busy = false;
  std::vector<uint8_t> cpu;  // E5: cuadro entregado por Push
};

std::mutex g_mutex;
std::condition_variable g_cv;
Slot g_slots[kSlots];
std::deque<int> g_queue;
ComPtr<ID3D12Fence> g_fence;
uint64_t g_fence_value = 0;
std::atomic<uint64_t> g_dropped{0};

bool WaitFence(uint64_t value, uint32_t timeout_ms) {
  if (!g_fence || g_fence->GetCompletedValue() >= value) return true;
  HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  if (!event) return false;
  const bool ok = SUCCEEDED(g_fence->SetEventOnCompletion(value, event)) &&
                  WaitForSingleObject(event, timeout_ms) == WAIT_OBJECT_0;
  CloseHandle(event);
  return ok;
}

bool Idle(const Slot& s) {
  return !s.busy && (!g_fence || g_fence->GetCompletedValue() >= s.fence_value);
}

}  // namespace

void Capture(ID3D12Device* device, ID3D12CommandQueue* queue, ID3D12Resource* source,
             D3D12_RESOURCE_STATES state) {
  if (!enabled.load(std::memory_order_acquire)) return;
  std::lock_guard lock(g_mutex);
  int index = -1;
  for (int i = 0; i < kSlots && index < 0; ++i) {
    if (Idle(g_slots[i])) index = i;
  }
  if (index < 0) {
    g_dropped.fetch_add(1, std::memory_order_relaxed);
    return;
  }
  Slot& s = g_slots[index];
  s.source.Reset();
  if (!g_fence &&
      FAILED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&g_fence)))) {
    return;
  }
  if (!s.allocator) {
    if (FAILED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,
                                              IID_PPV_ARGS(&s.allocator)))) {
      return;
    }
    if (FAILED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, s.allocator.Get(),
                                         nullptr, IID_PPV_ARGS(&s.list)))) {
      s.allocator.Reset();
      return;
    }
  } else if (FAILED(s.allocator->Reset()) || FAILED(s.list->Reset(s.allocator.Get(), nullptr))) {
    s.list.Reset();
    s.allocator.Reset();
    return;
  }
  const D3D12_RESOURCE_DESC desc = source->GetDesc();
  D3D12_TEXTURE_COPY_LOCATION dst = {}, src = {};
  UINT64 total = 0;
  device->GetCopyableFootprints(&desc, 0, 1, 0, &dst.PlacedFootprint, nullptr, nullptr, &total);
  if (!s.buffer || s.size < total) {
    s.mapped = nullptr;
    s.buffer.Reset();
    D3D12_RESOURCE_DESC bd;
    d3d12::util::FillBufferResourceDesc(bd, total, D3D12_RESOURCE_FLAG_NONE);
    if (FAILED(device->CreateCommittedResource(&d3d12::util::kHeapPropertiesReadback,
                                               D3D12_HEAP_FLAG_NONE, &bd,
                                               D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                               IID_PPV_ARGS(&s.buffer))) ||
        FAILED(s.buffer->Map(0, nullptr, &s.mapped))) {
      s.buffer.Reset();
      s.mapped = nullptr;
      s.list->Close();
      return;
    }
    s.size = total;
  }
  D3D12_RESOURCE_BARRIER barrier = {};
  barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
  barrier.Transition.pResource = source;
  barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
  barrier.Transition.StateBefore = state;
  barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
  s.list->ResourceBarrier(1, &barrier);
  dst.pResource = s.buffer.Get();
  dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
  src.pResource = source;
  src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
  s.list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
  std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
  s.list->ResourceBarrier(1, &barrier);
  if (FAILED(s.list->Close())) return;
  ID3D12CommandList* lists[] = {s.list.Get()};
  queue->ExecuteCommandLists(1, lists);
  s.source = source;
  s.fence_value = ++g_fence_value;
  if (FAILED(queue->Signal(g_fence.Get(), s.fence_value))) return;
  s.busy = true;
  s.frame.pixels = static_cast<const uint8_t*>(s.mapped) + dst.PlacedFootprint.Offset;
  s.frame.rgba8 = false;
  s.frame.width = uint32_t(desc.Width);
  s.frame.height = desc.Height;
  s.frame.pitch = dst.PlacedFootprint.Footprint.RowPitch;
  s.frame.time_us = std::chrono::duration_cast<std::chrono::microseconds>(
                        std::chrono::steady_clock::now().time_since_epoch())
                        .count();
  s.frame.slot = index;
  g_queue.push_back(index);
  g_cv.notify_one();
}

void Push(const uint8_t* pixels, uint32_t width, uint32_t height, uint32_t pitch, bool rgba8, int64_t time_us) {
  if (!enabled.load(std::memory_order_acquire) || !pixels || !width || !height) return;
  std::lock_guard lock(g_mutex);
  int index = -1;
  for (int i = 0; i < kSlots && index < 0; ++i) {
    if (Idle(g_slots[i])) index = i;
  }
  if (index < 0) {
    g_dropped.fetch_add(1, std::memory_order_relaxed);
    return;
  }
  Slot& s = g_slots[index];
  s.source.Reset();
  s.cpu.resize(size_t(pitch) * height);
  std::memcpy(s.cpu.data(), pixels, s.cpu.size());
  s.fence_value = 0;
  s.busy = true;
  s.frame.pixels = s.cpu.data();
  s.frame.rgba8 = rgba8;
  s.frame.width = width;
  s.frame.height = height;
  s.frame.pitch = pitch;
  s.frame.time_us = time_us;
  s.frame.slot = index;
  g_queue.push_back(index);
  g_cv.notify_one();
}

bool Next(Frame& out, uint32_t timeout_ms) {
  std::unique_lock lock(g_mutex);
  if (!g_cv.wait_for(lock, std::chrono::milliseconds(timeout_ms),
                     [] { return !g_queue.empty(); })) {
    return false;
  }
  const int index = g_queue.front();
  const uint64_t value = g_slots[index].fence_value;
  lock.unlock();
  // Un solo consumidor: el hueco sigue ocupado hasta Release.
  if (!WaitFence(value, 500)) return false;
  lock.lock();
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
  for (Slot& s : g_slots) {
    if (Idle(s)) s.source.Reset();
  }
}

void Shutdown() {
  enabled.store(false);
  std::lock_guard lock(g_mutex);
  WaitFence(g_fence_value, 2000);
  g_queue.clear();
  for (Slot& s : g_slots) s = Slot{};
  g_fence.Reset();
  g_fence_value = 0;
}

}  // namespace rex::ui::ac6_tap
