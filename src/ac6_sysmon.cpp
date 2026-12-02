// Monitor del equipo para el menú F4 (ver ac6_sysmon.h). Trabajo propio.

#include "ac6_sysmon.h"

#include "vk/ac6_vk.h"

#include <rex/logging.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <deque>
#include <map>
#include <mutex>
#include <thread>
#include <tuple>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <dxgi.h>
#include <pdh.h>
#include <pdhmsg.h>
#define PSAPI_VERSION 2
#include <psapi.h>
#endif

namespace ac6::sysmon {
namespace {

std::mutex g_mutex;
std::condition_variable g_cv;
std::atomic<bool> g_active{false};
bool g_started = false;
Snapshot g_latest;
std::deque<float> g_hist[6];  // gpu, cpu, gpu temp, cpu temp, ram %, vram %

#if defined(_WIN32)

std::string Utf8(const wchar_t* w) {
  if (!w || !*w) return {};
  const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
  std::string s(size_t(std::max(n, 1)), '\0');
  WideCharToMultiByte(CP_UTF8, 0, w, -1, s.data(), n, nullptr, nullptr);
  s.resize(std::strlen(s.c_str()));
  // Nombres de fabricante con espacios de relleno.
  while (!s.empty() && s.back() == ' ') s.pop_back();
  return s;
}

uint64_t LuidKey(DWORD low, LONG high) { return (uint64_t(uint32_t(high)) << 32) | low; }

// ---- PDH, cargado en tiempo de ejecución (sin enlazar pdh.lib)
struct Pdh {
  using Open = PDH_STATUS(WINAPI*)(LPCWSTR, DWORD_PTR, PDH_HQUERY*);
  using Add = PDH_STATUS(WINAPI*)(PDH_HQUERY, LPCWSTR, DWORD_PTR, PDH_HCOUNTER*);
  using Collect = PDH_STATUS(WINAPI*)(PDH_HQUERY);
  using Array = PDH_STATUS(WINAPI*)(PDH_HCOUNTER, DWORD, LPDWORD, LPDWORD, PPDH_FMT_COUNTERVALUE_ITEM_W);
  using Value = PDH_STATUS(WINAPI*)(PDH_HCOUNTER, DWORD, LPDWORD, PPDH_FMT_COUNTERVALUE);
  Open open = nullptr;
  Add add = nullptr;
  Collect collect = nullptr;
  Array array = nullptr;
  Value value = nullptr;
  PDH_HQUERY query = nullptr;
  PDH_HCOUNTER gpu_engine = nullptr, gpu_adapter_mem = nullptr, gpu_process_mem = nullptr;
  PDH_HCOUNTER thermal = nullptr, cpu_perf = nullptr, cpu_freq = nullptr;
  bool thermal_tenths = false;  // «High Precision Temperature» va en décimas de kelvin

  bool Init() {
    HMODULE m = LoadLibraryW(L"pdh.dll");
    if (!m) return false;
    open = reinterpret_cast<Open>(GetProcAddress(m, "PdhOpenQueryW"));
    add = reinterpret_cast<Add>(GetProcAddress(m, "PdhAddEnglishCounterW"));
    collect = reinterpret_cast<Collect>(GetProcAddress(m, "PdhCollectQueryData"));
    array = reinterpret_cast<Array>(GetProcAddress(m, "PdhGetFormattedCounterArrayW"));
    value = reinterpret_cast<Value>(GetProcAddress(m, "PdhGetFormattedCounterValue"));
    if (!open || !add || !collect || !array || !value || open(nullptr, 0, &query) != ERROR_SUCCESS) return false;
    auto counter = [&](const wchar_t* path) {
      PDH_HCOUNTER c = nullptr;
      return add(query, path, 0, &c) == ERROR_SUCCESS ? c : nullptr;
    };
    gpu_engine = counter(L"\\GPU Engine(*)\\Utilization Percentage");
    gpu_adapter_mem = counter(L"\\GPU Adapter Memory(*)\\Dedicated Usage");
    gpu_process_mem = counter(L"\\GPU Process Memory(*)\\Dedicated Usage");
    thermal = counter(L"\\Thermal Zone Information(*)\\High Precision Temperature");
    thermal_tenths = thermal != nullptr;
    if (!thermal) thermal = counter(L"\\Thermal Zone Information(*)\\Temperature");
    cpu_perf = counter(L"\\Processor Information(_Total)\\% Processor Performance");
    cpu_freq = counter(L"\\Processor Information(_Total)\\Processor Frequency");
    return true;
  }

  // Todas las instancias de un contador con comodín.
  std::vector<std::pair<std::wstring, double>> Items(PDH_HCOUNTER c, DWORD format) {
    std::vector<std::pair<std::wstring, double>> out;
    if (!c) return out;
    DWORD bytes = 0, count = 0;
    if (array(c, format, &bytes, &count, nullptr) != PDH_MORE_DATA || !bytes) return out;
    std::vector<uint8_t> buf(bytes);
    auto* items = reinterpret_cast<PPDH_FMT_COUNTERVALUE_ITEM_W>(buf.data());
    if (array(c, format, &bytes, &count, items) != ERROR_SUCCESS) return out;
    for (DWORD i = 0; i < count; ++i) {
      if (items[i].FmtValue.CStatus != PDH_CSTATUS_VALID_DATA && items[i].FmtValue.CStatus != PDH_CSTATUS_NEW_DATA)
        continue;
      const double v = (format & PDH_FMT_LARGE) ? double(items[i].FmtValue.largeValue) : items[i].FmtValue.doubleValue;
      out.emplace_back(items[i].szName ? items[i].szName : L"", v);
    }
    return out;
  }

  double One(PDH_HCOUNTER c) {
    if (!c) return -1;
    PDH_FMT_COUNTERVALUE v{};
    if (value(c, PDH_FMT_DOUBLE | PDH_FMT_NOCAP100, nullptr, &v) != ERROR_SUCCESS) return -1;
    return v.CStatus == PDH_CSTATUS_VALID_DATA || v.CStatus == PDH_CSTATUS_NEW_DATA ? v.doubleValue : -1;
  }
};

// ---- D3DKMT (gdi32): temperatura, relojes, consumo y ventilador de la GPU, como el Administrador de tareas.
// Estructuras de d3dkmthk.h (Windows SDK 10.0.26100: KMTQAITYPE_NODEPERFDATA = 61, ADAPTERPERFDATA = 62).
struct KmtOpenFromLuid {
  LUID luid;
  UINT adapter;
};
struct KmtQuery {
  UINT adapter;
  UINT type;
  void* data;
  UINT size;
};
struct KmtAdapterPerf {
  UINT32 physical_index;
  ULONGLONG mem_freq, mem_freq_max, mem_freq_max_oc, mem_bandwidth, pcie_bandwidth;
  ULONG fan_rpm, power, temperature;  // power: décimas de % del máximo; temperature: décimas de °C
  UCHAR power_state_override;
};
struct KmtNodePerf {
  UINT32 node_ordinal, physical_index;
  ULONGLONG freq, freq_max, freq_max_oc;
  ULONG voltage, voltage_max, voltage_max_oc;
  ULONGLONG max_transition_latency;
};
constexpr UINT kNodePerfData = 61, kAdapterPerfData = 62;

struct Kmt {
  using OpenFn = LONG(APIENTRY*)(KmtOpenFromLuid*);
  using QueryFn = LONG(APIENTRY*)(const KmtQuery*);
  OpenFn open = nullptr;
  QueryFn query = nullptr;
  UINT adapter = 0;
  uint64_t luid = 0;

  bool Open(LUID l) {
    if (!open) {
      HMODULE m = LoadLibraryW(L"gdi32.dll");
      if (!m) return false;
      open = reinterpret_cast<OpenFn>(GetProcAddress(m, "D3DKMTOpenAdapterFromLuid"));
      query = reinterpret_cast<QueryFn>(GetProcAddress(m, "D3DKMTQueryAdapterInfo"));
    }
    if (!open || !query) return false;
    KmtOpenFromLuid o{l, 0};
    if (open(&o) < 0) return false;
    adapter = o.adapter;
    luid = LuidKey(l.LowPart, l.HighPart);
    return true;
  }

  bool AdapterPerf(KmtAdapterPerf& p) {
    if (!adapter) return false;
    p = {};
    KmtQuery q{adapter, kAdapterPerfData, &p, sizeof(p)};
    return query(&q) >= 0;
  }

  bool NodePerf(UINT node, KmtNodePerf& p) {
    if (!adapter) return false;
    p = {};
    p.node_ordinal = node;
    KmtQuery q{adapter, kNodePerfData, &p, sizeof(p)};
    return query(&q) >= 0;
  }
};

struct ProcPerf {  // SYSTEM_PROCESSOR_PERFORMANCE_INFORMATION
  LARGE_INTEGER idle, kernel, user, dpc, interrupt;
  ULONG interrupts;
};

std::string CpuName() {
  wchar_t buf[256] = {};
  DWORD bytes = sizeof(buf);
  if (RegGetValueW(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0",
                   L"ProcessorNameString", RRF_RT_REG_SZ, nullptr, buf, &bytes) != ERROR_SUCCESS)
    return {};
  std::string s = Utf8(buf);
  s.erase(0, s.find_first_not_of(' '));
  return s;
}

void Push(int i, float v) {
  g_hist[i].push_back(v);
  while (g_hist[i].size() > size_t(kHistory)) g_hist[i].pop_front();
}

void Worker() {
  Pdh pdh;
  const bool have_pdh = pdh.Init();
  Kmt kmt;
  using NtQsi = LONG(NTAPI*)(ULONG, PVOID, ULONG, PULONG);
  const auto nt_qsi = reinterpret_cast<NtQsi>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQuerySystemInformation"));
  SYSTEM_INFO si{};
  GetSystemInfo(&si);
  const int threads = int(si.dwNumberOfProcessors);
  std::vector<ProcPerf> prev_cores(static_cast<size_t>(threads)), cores(static_cast<size_t>(threads));
  bool have_prev_cores = false;
  uint64_t prev_proc_us = 0;
  auto prev_wall = std::chrono::steady_clock::now();
  uint64_t prev_gpu_us = 0, prev_gpu_n = 0, prev_busy = 0;
  ac6::vk::SessionCounters(prev_gpu_us, prev_gpu_n, prev_busy);
  const DWORD pid = GetCurrentProcessId();
  const std::string cpu_name = CpuName();
  uint64_t chosen_luid = 0;
  std::string gpu_name;
  double vram_total = -1;
  int node_3d = 0;
  bool first = true;

  for (;;) {
    {
      std::unique_lock lock(g_mutex);
      g_cv.wait_for(lock, std::chrono::milliseconds(int(kSampleSeconds * 1000)));
      if (!g_active.load()) {
        g_cv.wait(lock, [] { return g_active.load(); });
        first = true;  // tras dormir, las diferencias empiezan de nuevo
      }
    }
    Snapshot s;
    s.cpu_name = cpu_name;
    s.cpu_threads = threads;
    const auto wall = std::chrono::steady_clock::now();
    const double wall_s = std::chrono::duration<double>(wall - prev_wall).count();
    prev_wall = wall;

    // ---- CPU por núcleo y del juego
    if (nt_qsi && nt_qsi(8, cores.data(), ULONG(cores.size() * sizeof(ProcPerf)), nullptr) >= 0) {
      if (have_prev_cores && !first) {
        double sum = 0, worst = 0;
        for (int i = 0; i < threads; ++i) {
          const double idle = double(cores[i].idle.QuadPart - prev_cores[i].idle.QuadPart);
          const double total = double(cores[i].kernel.QuadPart - prev_cores[i].kernel.QuadPart) +
                               double(cores[i].user.QuadPart - prev_cores[i].user.QuadPart);  // kernel incluye idle
          const double load = total > 0 ? std::clamp(100.0 * (1.0 - idle / total), 0.0, 100.0) : 0.0;
          sum += load;
          worst = std::max(worst, load);
        }
        s.cpu_load = float(sum / threads);
        s.cpu_core_max = float(worst);
      }
      prev_cores = cores;
      have_prev_cores = true;
    }
    FILETIME c, e, k, u;
    if (GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &u)) {
      const uint64_t us = ((uint64_t(k.dwHighDateTime) << 32 | k.dwLowDateTime) +
                           (uint64_t(u.dwHighDateTime) << 32 | u.dwLowDateTime)) / 10;
      if (!first && prev_proc_us && wall_s > 0)
        s.cpu_load_game = float(std::clamp(double(us - prev_proc_us) / 1e6 / wall_s / threads * 100.0, 0.0, 100.0));
      prev_proc_us = us;
    }

    // ---- RAM
    MEMORYSTATUSEX ms{};
    ms.dwLength = sizeof(ms);
    if (GlobalMemoryStatusEx(&ms)) {
      s.ram_total_gb = double(ms.ullTotalPhys) / (1ull << 30);
      s.ram_used_gb = double(ms.ullTotalPhys - ms.ullAvailPhys) / (1ull << 30);
    }
    PROCESS_MEMORY_COUNTERS_EX pm{};
    if (K32GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pm), sizeof(pm))) {
      s.ram_game_gb = double(pm.PrivateUsage) / (1ull << 30);
      s.ram_game_ws_gb = double(pm.WorkingSetSize) / (1ull << 30);
    }

    // ---- Contadores de Windows
    if (have_pdh && pdh.collect(pdh.query) == ERROR_SUCCESS && !first) {
      // Carga por motor (adaptador + motor): suma de los procesos; la de la GPU es la del motor más cargado.
      std::map<std::tuple<uint64_t, unsigned, unsigned>, double> engines, game_engines;
      std::map<uint64_t, double> game_by_luid;
      std::map<std::tuple<uint64_t, unsigned, unsigned>, bool> is_3d;
      for (const auto& [name, v] : pdh.Items(pdh.gpu_engine, PDH_FMT_DOUBLE | PDH_FMT_NOCAP100)) {
        unsigned ipid = 0, lo = 0, hi = 0, phys = 0, eng = 0;
        wchar_t type[64] = {};
        if (std::swscanf(name.c_str(), L"pid_%u_luid_0x%x_0x%x_phys_%u_eng_%u_engtype_%63ls", &ipid, &hi, &lo, &phys,
                         &eng, type) < 5)
          continue;
        const auto key = std::make_tuple(LuidKey(lo, LONG(hi)), phys, eng);
        engines[key] += v;
        if (std::wcscmp(type, L"3D") == 0) is_3d[key] = true;
        if (ipid == pid) {
          game_engines[key] += v;
          game_by_luid[LuidKey(lo, LONG(hi))] += v;
        }
      }
      if (!chosen_luid && !game_by_luid.empty()) {
        chosen_luid = std::max_element(game_by_luid.begin(), game_by_luid.end(),
                                       [](auto& a, auto& b) { return a.second < b.second; })->first;
        for (const auto& [key, three_d] : is_3d)
          if (three_d && std::get<0>(key) == chosen_luid) node_3d = int(std::get<2>(key));
        // Nombre y memoria total (DXGI), y el adaptador para las temperaturas (D3DKMT).
        using Create = HRESULT(WINAPI*)(REFIID, void**);
        if (HMODULE dxgi = LoadLibraryW(L"dxgi.dll")) {
          if (auto create = reinterpret_cast<Create>(GetProcAddress(dxgi, "CreateDXGIFactory1"))) {
            IDXGIFactory1* f = nullptr;
            if (SUCCEEDED(create(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(&f))) && f) {
              IDXGIAdapter1* a = nullptr;
              for (UINT i = 0; f->EnumAdapters1(i, &a) != DXGI_ERROR_NOT_FOUND; ++i) {
                DXGI_ADAPTER_DESC1 d{};
                if (SUCCEEDED(a->GetDesc1(&d)) && LuidKey(d.AdapterLuid.LowPart, d.AdapterLuid.HighPart) == chosen_luid) {
                  gpu_name = Utf8(d.Description);
                  vram_total = double(d.DedicatedVideoMemory) / (1ull << 30);
                  kmt.Open(d.AdapterLuid);
                }
                a->Release();
              }
              f->Release();
            }
          }
        }
      }
      if (chosen_luid) {
        double total = 0, game = 0;
        for (const auto& [key, v] : engines)
          if (std::get<0>(key) == chosen_luid) total = std::max(total, v);
        for (const auto& [key, v] : game_engines)
          if (std::get<0>(key) == chosen_luid) game = std::max(game, v);
        s.gpu_load = float(std::min(100.0, total));
        s.gpu_load_game = float(std::min(100.0, game));
        double used = 0, game_mem = 0;
        for (const auto& [name, v] : pdh.Items(pdh.gpu_adapter_mem, PDH_FMT_LARGE)) {
          unsigned lo = 0, hi = 0;
          if (std::swscanf(name.c_str(), L"luid_0x%x_0x%x", &hi, &lo) == 2 && LuidKey(lo, LONG(hi)) == chosen_luid)
            used += v;
        }
        for (const auto& [name, v] : pdh.Items(pdh.gpu_process_mem, PDH_FMT_LARGE)) {
          unsigned ipid = 0, lo = 0, hi = 0;
          if (std::swscanf(name.c_str(), L"pid_%u_luid_0x%x_0x%x", &ipid, &hi, &lo) == 3 && ipid == pid &&
              LuidKey(lo, LONG(hi)) == chosen_luid)
            game_mem += v;
        }
        s.vram_used_gb = used / double(1ull << 30);
        s.vram_game_gb = game_mem / double(1ull << 30);
      }
      // Temperatura de la CPU: la zona térmica más caliente.
      double hottest = -1;
      for (const auto& [name, v] : pdh.Items(pdh.thermal, PDH_FMT_DOUBLE)) {
        const double celsius = (pdh.thermal_tenths ? v / 10.0 : v) - 273.15;
        if (celsius > 0 && celsius < 150) hottest = std::max(hottest, celsius);
      }
      // Muchas placas dan una zona térmica fija o de la carcasa (p. ej. 16,9 °C con un Ryzen 5600X en marcha): por
      // debajo de 25 °C no es la de la CPU y se muestra como no disponible en vez de un dato falso.
      s.cpu_temp = hottest >= 25.0 ? float(hottest) : -1.0f;
      const double perf = pdh.One(pdh.cpu_perf), freq = pdh.One(pdh.cpu_freq);
      if (perf > 0 && freq > 0) s.cpu_mhz = float(freq * perf / 100.0);
    }
    s.gpu_name = gpu_name;
    s.vram_total_gb = vram_total;

    KmtAdapterPerf ap;
    if (kmt.AdapterPerf(ap)) {
      if (ap.temperature > 0 && ap.temperature < 1500) s.gpu_temp = float(ap.temperature) / 10.0f;
      if (ap.power > 0) s.gpu_power = float(ap.power) / 10.0f;
      if (ap.fan_rpm > 0) s.gpu_fan_rpm = int(ap.fan_rpm);
      if (ap.mem_freq > 0) s.gpu_mem_mhz = float(double(ap.mem_freq) / 1e6);
    }
    KmtNodePerf np;
    if (kmt.NodePerf(UINT(node_3d), np) && np.freq > 0) {
      s.gpu_mhz = float(double(np.freq) / 1e6);
      if (np.freq_max > 0) s.gpu_mhz_max = float(double(np.freq_max) / 1e6);
    }

    uint64_t gpu_us = 0, gpu_n = 0, busy = 0;
    ac6::vk::SessionCounters(gpu_us, gpu_n, busy);
    if (gpu_n > prev_gpu_n) s.gpu_frame_ms = float(double(gpu_us - prev_gpu_us) / 1000.0 / double(gpu_n - prev_gpu_n));
    prev_gpu_us = gpu_us;
    prev_gpu_n = gpu_n;
    (void)prev_busy;

    s.valid = !first;
    first = false;
    static bool logged = false;
    if (s.valid && !logged && s.gpu_load >= 0) {
      logged = true;
      REXLOG_WARN("AC6 monitor: GPU {} carga {:.0f}% (juego {:.0f}%), {:.0f} C, {:.0f}/{:.0f} MHz, VRAM {:.2f}/{:.1f} GB; "
                  "CPU {} ({} hilos) carga {:.0f}% (juego {:.0f}%, núcleo máx {:.0f}%), {:.0f} MHz, {:.1f} C; "
                  "RAM {:.1f}/{:.1f} GB, juego {:.2f} GB",
                  s.gpu_name, s.gpu_load, s.gpu_load_game, s.gpu_temp, s.gpu_mhz, s.gpu_mhz_max, s.vram_used_gb,
                  s.vram_total_gb, s.cpu_name, s.cpu_threads, s.cpu_load, s.cpu_load_game, s.cpu_core_max, s.cpu_mhz,
                  s.cpu_temp, s.ram_used_gb, s.ram_total_gb, s.ram_game_gb);
    }
    std::lock_guard lock(g_mutex);
    if (s.valid) {
      g_latest = s;
      Push(0, s.gpu_load);
      Push(1, s.cpu_load);
      Push(2, s.gpu_temp);
      Push(3, s.cpu_temp);
      Push(4, s.ram_total_gb > 0 ? float(100.0 * s.ram_used_gb / s.ram_total_gb) : -1.0f);
      Push(5, s.vram_total_gb > 0 && s.vram_used_gb >= 0 ? float(100.0 * s.vram_used_gb / s.vram_total_gb) : -1.0f);
    }
  }
}

#endif

}  // namespace

void SetActive(bool active) {
#if defined(_WIN32)
  if (g_active.exchange(active) == active) return;
  std::lock_guard lock(g_mutex);
  if (active && !g_started) {
    g_started = true;
    std::thread(Worker).detach();
  }
  if (!active) {
    for (auto& h : g_hist) h.clear();
    g_latest = {};
  }
  g_cv.notify_all();
#else
  (void)active;
#endif
}

Snapshot Latest() {
  std::lock_guard lock(g_mutex);
  return g_latest;
}

History GetHistory() {
  std::lock_guard lock(g_mutex);
  History h;
  std::vector<float>* out[] = {&h.gpu_load, &h.cpu_load, &h.gpu_temp, &h.cpu_temp, &h.ram_pct, &h.vram_pct};
  for (int i = 0; i < 6; ++i) out[i]->assign(g_hist[i].begin(), g_hist[i].end());
  return h;
}

}  // namespace ac6::sysmon
