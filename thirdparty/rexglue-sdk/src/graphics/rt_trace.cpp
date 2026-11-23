// AC6Recomp: traza de render targets por cuadro (ver rt_trace.h).

#include <rex/graphics/rt_trace.h>

#include <cstdarg>
#include <cstdio>
#include <string>

#include <rex/cvar.h>

REXCVAR_DEFINE_STRING(ac6_rt_trace_file, "", "AC6/Performance",
                      "Testing: write a per-frame render target trace (draws, EDRAM transfers, "
                      "resolves) to this file");
REXCVAR_DEFINE_INT32(ac6_rt_trace_start_frame, 0, "AC6/Performance",
                     "Testing: first frame (counted by swaps) of the render target trace");
REXCVAR_DEFINE_INT32(ac6_rt_trace_frames, 2, "AC6/Performance",
                     "Testing: number of frames in the render target trace");

namespace rex::graphics::rt_trace {
namespace {
uint32_t g_frame = 0;
uint32_t g_opened_frame = 0;
bool g_active = false;
bool g_done = false;
FILE* g_file = nullptr;
}  // namespace

bool Active() { return g_active; }

void Printf(const char* format, ...) {
  if (!g_active || !g_file) return;
  va_list args;
  va_start(args, format);
  std::vfprintf(g_file, format, args);
  va_end(args);
  std::fputc('\n', g_file);
}

void FrameBoundary() {
  ++g_frame;
  if (g_done) return;
  const std::string path = REXCVAR_GET(ac6_rt_trace_file);
  if (path.empty()) return;
  const int32_t start = REXCVAR_GET(ac6_rt_trace_start_frame);
  const int32_t frames = REXCVAR_GET(ac6_rt_trace_frames);
  if (!g_active && int64_t(g_frame) >= start) {
    g_file = std::fopen(path.c_str(), "w");
    g_active = g_file != nullptr;
    g_opened_frame = g_frame;
    if (!g_active) {
      g_done = true;
      return;
    }
  }
  if (g_active) {
    if (int64_t(g_frame) >= int64_t(g_opened_frame) + frames) {
      std::fclose(g_file);
      g_file = nullptr;
      g_active = false;
      g_done = true;
      return;
    }
    std::fprintf(g_file, "F %u\n", g_frame);
  }
}

}  // namespace rex::graphics::rt_trace
