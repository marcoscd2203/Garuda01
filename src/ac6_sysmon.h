#pragma once
// Monitor del equipo para la página Rendimiento del menú F4 (trabajo propio): carga, relojes y temperatura de la
// GPU y la CPU, memoria de vídeo y RAM, del sistema y del juego. Solo mide mientras el menú está abierto.
//
// Fuentes (sin controladores ni programas extra; todo se carga en tiempo de ejecución):
//  - GPU: contadores de rendimiento de Windows «GPU Engine» y «GPU Adapter/Process Memory» (los del Administrador
//    de tareas) y D3DKMTQueryAdapterInfo (ADAPTERPERFDATA / NODEPERFDATA): temperatura, reloj, consumo y
//    ventilador, si el controlador los da (WDDM 2.7+). Nombre y memoria total: DXGI.
//  - CPU: NtQuerySystemInformation (carga por núcleo), GetProcessTimes (juego), «Processor Information»
//    (frecuencia real) y «Thermal Zone Information» (temperatura de la zona térmica ACPI: Windows no da la del
//    encapsulado de la CPU sin un controlador; si la placa no la expone, sale «no disponible»).
//  - RAM: GlobalMemoryStatusEx y GetProcessMemoryInfo.
//  - Tiempo de GPU por cuadro: las marcas de tiempo del renderer Vulkan.

#include <string>
#include <vector>

namespace ac6::sysmon {

struct Snapshot {
  bool valid = false;
  // GPU (-1 = no disponible)
  std::string gpu_name;
  float gpu_load = -1;        // % del motor más cargado, todo el sistema (como el Administrador de tareas)
  float gpu_load_game = -1;   // % que usa el juego
  float gpu_temp = -1;        // °C
  float gpu_mhz = -1, gpu_mhz_max = -1;
  float gpu_mem_mhz = -1;
  float gpu_power = -1;       // % del consumo máximo (TDP)
  int gpu_fan_rpm = -1;
  double vram_total_gb = -1, vram_used_gb = -1, vram_game_gb = -1;
  float gpu_frame_ms = -1;    // tiempo de GPU de la escena por cuadro
  // CPU
  std::string cpu_name;
  int cpu_threads = 0;
  float cpu_load = -1, cpu_load_game = -1, cpu_core_max = -1;
  float cpu_mhz = -1;
  float cpu_temp = -1;
  // RAM
  double ram_total_gb = -1, ram_used_gb = -1, ram_game_gb = -1, ram_game_ws_gb = -1;
};

// Historial para las gráficas (una muestra cada medio segundo, el más antiguo primero).
struct History {
  std::vector<float> gpu_load, cpu_load, gpu_temp, cpu_temp, ram_pct, vram_pct;
};

constexpr int kHistory = 120;           // 60 s
constexpr float kSampleSeconds = 0.5f;

// Con el menú abierto se mide; cerrado, el hilo duerme.
void SetActive(bool active);
Snapshot Latest();
History GetHistory();

}  // namespace ac6::sysmon
