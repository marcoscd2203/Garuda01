// Censo del dispositivo D3D del juego (fase 3 del renderer nativo, trabajo propio).
//
// Con ac6_d3d_census_file, durante ac6_d3d_census_ms milisegundos, cada draw del
// juego escribe al archivo la memoria de su objeto dispositivo D3D (después de que
// el draw vuelque el estado pendiente). El procesador de comandos escribe a la vez
// sus registros por draw (ac6_cp_census_file, SDK). herramientas/mapa_d3d.py alinea
// los dos flujos y busca en qué campo del dispositivo está cada registro.
//
// Registro (little endian): "DRW1", u32 secuencia, u32 tipo, u32 primitiva,
// u32 cantidad, u32 dispositivo, u64 microsegundos, u32 bytes, memoria (big endian).

#include "ac6_d3d_census.h"

#include <rex/cvar.h>
#include <rex/logging.h>

#include <chrono>
#include <cstdio>
#include <mutex>
#include <string>

REXCVAR_DEFINE_STRING(ac6_d3d_census_file, "", "AC6/Testing",
                      "Censo del dispositivo D3D: archivo donde volcar el dispositivo en cada "
                      "draw (se abre al ponerlo)");
REXCVAR_DEFINE_INT32(ac6_d3d_census_ms, 40, "AC6/Testing",
                     "Censo del dispositivo D3D: milisegundos que dura");

namespace ac6::d3dcensus {
namespace {

constexpr uint32_t kDeviceBytes = 0x5A00;

std::mutex g_mutex;
FILE* g_file = nullptr;
bool g_done = false;
int64_t g_start_us = 0;
uint32_t g_seq = 0;

int64_t NowUs() {
  return std::chrono::duration_cast<std::chrono::microseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

}  // namespace

void OnDraw(uint32_t kind, uint32_t device, uint32_t prim, uint32_t count, const uint8_t* base) {
  if (g_done) return;
  const std::string& path = REXCVAR_GET(ac6_d3d_census_file);
  if (path.empty() || !device) return;
  std::lock_guard lock(g_mutex);
  const int64_t now = NowUs();
  if (!g_file) {
    g_file = std::fopen(path.c_str(), "wb");
    if (!g_file) {
      g_done = true;
      return;
    }
    g_start_us = now;
    REXLOG_WARN("AC6 censo D3D: grabando {} ms en {}", REXCVAR_GET(ac6_d3d_census_ms), path);
  }
  if (now - g_start_us > int64_t(REXCVAR_GET(ac6_d3d_census_ms)) * 1000) {
    std::fclose(g_file);
    g_file = nullptr;
    g_done = true;
    REXLOG_WARN("AC6 censo D3D: {} draws", g_seq);
    return;
  }
  const uint32_t header[6] = {0x31575244u /* DRW1 */, g_seq++, kind, prim, count, device};
  std::fwrite(header, sizeof(header), 1, g_file);
  const uint64_t t = uint64_t(now);
  std::fwrite(&t, sizeof(t), 1, g_file);
  const uint32_t bytes = kDeviceBytes;
  std::fwrite(&bytes, sizeof(bytes), 1, g_file);
  std::fwrite(base + device, kDeviceBytes, 1, g_file);
}

}  // namespace ac6::d3dcensus
