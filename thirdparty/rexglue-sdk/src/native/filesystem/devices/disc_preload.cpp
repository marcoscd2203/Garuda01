// AC6Recomp: precarga de la imagen del disco.
//
// La ISO está mapeada en memoria y el juego la lee a trozos según los necesita. En un disco mecánico cada
// trozo que no está en la caché de Windows es una búsqueda (10-20 ms), y las del menú, el audio y los videos se
// cruzan: tirones y cortes de sonido. Este hilo la lee entera en segundo plano, con E/S de prioridad baja
// (las lecturas del juego van siempre antes), y la deja en la caché del sistema: desde ahí el mapeo la sirve
// sin tocar el disco. Primero van los bloques que el juego pidió en partidas anteriores (en el orden en que los
// pidió, guardado en cache/precarga-disco.txt junto al exe) y luego el resto. Si queda poca memoria libre se
// detiene. En un SSD termina en unos segundos.

#include <rex/filesystem/devices/disc_preload.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <functional>
#include <string>
#include <thread>
#include <vector>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <psapi.h>
#endif

#include <rex/cvar.h>
#include <rex/logging.h>

REXCVAR_DEFINE_BOOL(ac6_disc_warm_modules, true, "AC6/Rendimiento",
                    "Carga en memoria al empezar el exe y las DLL del juego.");
REXCVAR_DEFINE_BOOL(ac6_disc_preload, true, "AC6/Rendimiento",
                    "Lee la imagen del disco en segundo plano al arrancar para que el juego no espere al disco");
REXCVAR_DEFINE_INT32(ac6_disc_preload_reserve_mb, 3072, "AC6/Rendimiento",
                     "Memoria libre que la precarga del disco deja sin tocar (MB)");

namespace rex::filesystem {
namespace {

std::mutex g_extra_mutex;
std::vector<std::filesystem::path> g_extra_dirs;  // carpetas que añade el port (DLC)
std::vector<std::function<bool()>> g_tasks;       // trabajo del port (texturas HD)

constexpr size_t kBlockShift = 22;  // bloques de 4 MB
constexpr size_t kBlock = size_t(1) << kBlockShift;
// Cada lectura de la precarga es de 1 MB (~10 ms en un disco mecánico) y espera a que el juego lleve
// este tiempo sin leer: así no se pone delante de sus lecturas (antes, 4 MB = ~42 ms de espera para cada una).
constexpr size_t kChunk = size_t(1) << 20;
constexpr auto kYield = std::chrono::milliseconds(150);
std::atomic<int64_t> g_last_game_read{0};

int64_t NowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::steady_clock::now().time_since_epoch()).count();
}

std::atomic<bool> g_paused{false};

// Pantalla de preparación del primer inicio: mientras está, el juego aún no ha arrancado y la precarga lee a
// toda velocidad (sin esperas ni prioridad baja). Al quitarla vuelve al modo de segundo plano en el mismo hilo.
std::atomic<bool> g_foreground{false};
std::atomic<bool> g_fg_reached{false};  // ya leyó lo que pide la preparación (archivos del port y bloques calientes)
std::atomic<uint64_t> g_prog_done{0}, g_prog_total{0};
std::atomic<uint32_t> g_thread_id{0};
thread_local bool t_background = false;

#if defined(_WIN32)
void ApplyMode() {
  if (GetCurrentThreadId() != g_thread_id.load(std::memory_order_relaxed)) return;
  const bool want = !g_foreground.load(std::memory_order_relaxed);
  if (want == t_background) return;
  t_background = want;
  if (want) {
    SetThreadPriority(GetCurrentThread(), THREAD_MODE_BACKGROUND_BEGIN);
    SetBackgroundEfficiency();
  } else {
    SetThreadPriority(GetCurrentThread(), THREAD_MODE_BACKGROUND_END);
    THREAD_POWER_THROTTLING_STATE state{};
    state.Version = THREAD_POWER_THROTTLING_CURRENT_VERSION;
    state.ControlMask = THREAD_POWER_THROTTLING_EXECUTION_SPEED;  // StateMask 0: sin EcoQoS
    SetThreadInformation(GetCurrentThread(), ThreadPowerThrottling, &state, sizeof(state));
  }
}
#else
void ApplyMode() {}
#endif

void YieldToGame() {
  ApplyMode();
  if (g_foreground.load(std::memory_order_relaxed)) return;
  // En vuelo, el juego lee del disco a ratos mientras juega: una lectura de la precarga delante (con el cabezal de
  // un disco mecánico en otro sitio) le costaba 60-130 ms y un tirón. Se espera a que deje de volar.
  while (g_paused.load(std::memory_order_relaxed)) std::this_thread::sleep_for(std::chrono::milliseconds(100));
  for (int i = 0; i < 100 && NowMs() - g_last_game_read.load(std::memory_order_relaxed) < kYield.count(); ++i)
    std::this_thread::sleep_for(std::chrono::milliseconds(25));
}

struct State {
  std::mutex mutex;
  std::vector<uint8_t> touched;     // bloques que el juego ya ha leído en esta sesión
  std::vector<uint32_t> order;      // orden de la primera lectura de cada bloque
  std::atomic<bool> dirty{false};
  std::atomic<bool> started{false};
};

State& S() {
  static State s;
  return s;
}

std::filesystem::path ExeDir() {
#if defined(_WIN32)
  wchar_t buffer[MAX_PATH * 2] = {};
  const DWORD len = GetModuleFileNameW(nullptr, buffer, DWORD(std::size(buffer)));
  if (len > 0 && len < std::size(buffer)) return std::filesystem::path(buffer).parent_path();
#endif
  std::error_code ec;
  return std::filesystem::current_path(ec);
}

std::filesystem::path ListPath() { return ExeDir() / "cache" / "precarga-disco.txt"; }

std::vector<uint32_t> LoadList(size_t blocks) {
  std::vector<uint32_t> list;
  std::ifstream in(ListPath());
  // Primera partida: la lista que trae el port (orden de lectura del menú y la campaña en sus pruebas).
  if (!in) in = std::ifstream(ExeDir() / "precarga-disco-inicial.txt");
  uint64_t b = 0;
  while (in >> b)
    if (b < blocks) list.push_back(uint32_t(b));
  return list;
}

// Lista nueva: lo leído en esta sesión en su orden y detrás lo de antes que no se ha vuelto a pedir.
void SaveList(const std::vector<uint32_t>& previous) {
  State& s = S();
  if (!s.dirty.exchange(false)) return;
  std::vector<uint32_t> list;
  std::vector<uint8_t> seen;
  {
    std::lock_guard lock(s.mutex);
    list = s.order;
    seen = s.touched;
  }
  for (uint32_t b : previous)
    if (b < seen.size() && !seen[b]) list.push_back(b), seen[b] = 1;
  std::error_code ec;
  const auto path = ListPath();
  std::filesystem::create_directories(path.parent_path(), ec);
  const auto tmp = path.string() + ".tmp";
  {
    std::ofstream out(tmp, std::ios::trunc);
    for (uint32_t b : list) out << b << '\n';
    if (!out) return;
  }
  std::filesystem::rename(tmp, path, ec);
}

#if defined(_WIN32)
// El exe recompilado (~34 MB) y las DLL de reescalado están en el mismo disco que la ISO: el código que se ejecuta
// por primera vez (una cinemática, un menú nuevo) se carga de disco a fallos de página, con el hilo parado
// 50-120 ms sin CPU ni lecturas a la vista. Se piden todas sus páginas de una vez al empezar.
void WarmModules() {
  using Fn = BOOL(WINAPI*)(HANDLE, ULONG_PTR, PWIN32_MEMORY_RANGE_ENTRY, ULONG);
  const auto prefetch = reinterpret_cast<Fn>(
      reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "PrefetchVirtualMemory")));
  if (!prefetch) return;
  wchar_t exe_path[MAX_PATH];
  const DWORD n = GetModuleFileNameW(nullptr, exe_path, MAX_PATH);
  if (!n || n >= MAX_PATH) return;
  const std::wstring dir = std::filesystem::path(exe_path).parent_path().wstring();
  HMODULE modules[512];
  DWORD bytes = 0;
  if (!K32EnumProcessModules(GetCurrentProcess(), modules, sizeof(modules), &bytes)) return;
  std::vector<WIN32_MEMORY_RANGE_ENTRY> ranges;
  for (DWORD i = 0; i < std::min<DWORD>(bytes / sizeof(HMODULE), 512); ++i) {
    wchar_t path[MAX_PATH];
    const DWORD len = GetModuleFileNameW(modules[i], path, MAX_PATH);
    if (!len || len >= MAX_PATH || _wcsnicmp(path, dir.c_str(), dir.size()) != 0) continue;
    MODULEINFO info{};
    if (K32GetModuleInformation(GetCurrentProcess(), modules[i], &info, sizeof(info)))
      ranges.push_back({info.lpBaseOfDll, info.SizeOfImage});
  }
  if (ranges.empty()) return;
  const auto t0 = std::chrono::steady_clock::now();
  prefetch(GetCurrentProcess(), ranges.size(), ranges.data(), 0);
  // La lectura anticipada solo deja las páginas en la caché del sistema: si se tocan aquí entran en el conjunto de
  // trabajo del proceso y el hilo del juego ya no espera al disco la primera vez que ejecuta ese código.
  // Región por región: solo se leen páginas confirmadas y legibles (una de guarda o sin acceso cerraría el juego).
  size_t bytes_touched = 0;
  constexpr DWORD kReadable = PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READ |
                              PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
  for (const auto& r : ranges) {
    auto* p = static_cast<uint8_t*>(r.VirtualAddress);
    auto* const end = p + r.NumberOfBytes;
    while (p < end) {
      MEMORY_BASIC_INFORMATION mbi{};
      if (!VirtualQuery(p, &mbi, sizeof(mbi)) || !mbi.RegionSize) break;
      auto* const region_end = std::min(end, static_cast<uint8_t*>(mbi.BaseAddress) + mbi.RegionSize);
      if (mbi.State == MEM_COMMIT && (mbi.Protect & kReadable) && !(mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS))) {
        for (const volatile uint8_t* q = p; q < region_end; q += 4096) (void)*q;
        bytes_touched += size_t(region_end - p);
      }
      p = region_end;
    }
  }
  REXLOG_INFO("AC6 disco: código del juego en memoria ({} módulos, {:.0f} MB en {:.1f} s)", ranges.size(),
              bytes_touched / 1048576.0,
              std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
}
#endif

#if defined(_WIN32)
uint64_t AvailableBytes() {
  MEMORYSTATUSEX m{};
  m.dwLength = sizeof(m);
  return GlobalMemoryStatusEx(&m) ? m.ullAvailPhys : 0;
}

uint64_t DirBytes(const std::filesystem::path& dir) {
  uint64_t total = 0;
  std::error_code ec;
  for (auto it = std::filesystem::recursive_directory_iterator(dir, ec);
       !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec))
    if (it->is_regular_file(ec)) total += it->file_size(ec);
  return total;
}

void Run(std::filesystem::path iso, size_t size) {
  g_thread_id.store(GetCurrentThreadId());
  struct Reached {
    ~Reached() { g_fg_reached = true; }
  } reached_on_exit;
  ApplyMode();
  // Al arrancar el juego lee sin parar unos segundos: leer a la vez le costaba lecturas de 256 KB de 300-700 ms
  // y medio segundo más de imagen congelada. Se empieza cuando el juego ya leyó algo y lleva 1 s sin leer
  // (con la pantalla de preparación el juego aún no ha arrancado: se empieza ya).
  for (int i = 0; i < 600 && !g_foreground && g_last_game_read.load(std::memory_order_relaxed) == 0; ++i)
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
  for (int i = 0; i < 600 && !g_foreground && NowMs() - g_last_game_read.load(std::memory_order_relaxed) < 1000; ++i)
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
  ApplyMode();
  if (REXCVAR_GET(ac6_disc_warm_modules)) WarmModules();
  const size_t blocks = (size + kBlock - 1) >> kBlockShift;
  const std::vector<uint32_t> previous = LoadList(blocks);
  HANDLE file = CreateFileW(iso.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                            FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
  if (file == INVALID_HANDLE_VALUE) return;
  std::vector<uint8_t> buffer(kChunk);  // cada lectura es de kChunk: no hace falta más
  std::vector<uint8_t> done(blocks, 0);
  const uint64_t reserve = uint64_t(std::max(512, REXCVAR_GET(ac6_disc_preload_reserve_mb))) << 20;
  const auto start = std::chrono::steady_clock::now();
  auto last_save = start;
  size_t read_blocks = 0;
  uint64_t read_bytes = 0;
  bool stopped = false;
  auto read = [&](uint32_t b) {
    if (done[b]) return true;
    done[b] = 1;
    if (AvailableBytes() < reserve + kBlock) return false;
    const uint64_t begin = uint64_t(b) << kBlockShift;
    const uint64_t end = std::min<uint64_t>(begin + kBlock, size);
    for (uint64_t pos = begin; pos < end; pos += kChunk) {
      YieldToGame();
      LARGE_INTEGER at;
      at.QuadPart = LONGLONG(pos);
      if (!SetFilePointerEx(file, at, nullptr, FILE_BEGIN)) break;
      DWORD got = 0;
      if (!ReadFile(file, buffer.data(), DWORD(std::min<uint64_t>(kChunk, end - pos)), &got, nullptr) || !got) break;
      read_bytes += got;
      if (!g_fg_reached.load(std::memory_order_relaxed)) g_prog_done += got;
    }
    ++read_blocks;
    const auto now = std::chrono::steady_clock::now();
    if (now - last_save > std::chrono::seconds(30)) {
      SaveList(previous);
      last_save = now;
    }
    return true;
  };
  // Archivos del port junto al exe que el juego lee al usar algo por primera vez (miles de archivos pequeños:
  // en un disco mecánico cada uno es una búsqueda).
  uint64_t file_bytes = 0;
  size_t files = 0;
  auto warm_dir = [&](const std::filesystem::path& dir) {
    std::error_code ec;
    for (auto it = std::filesystem::recursive_directory_iterator(dir, ec);
         !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
      if (!it->is_regular_file(ec)) continue;
      if (AvailableBytes() < reserve + kBlock) return false;
      HANDLE f = CreateFileW(it->path().c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                             OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
      if (f == INVALID_HANDLE_VALUE) continue;
      DWORD got = 0;
      YieldToGame();
      while (ReadFile(f, buffer.data(), DWORD(kChunk), &got, nullptr) && got) {
        file_bytes += got;
        g_prog_done += got;
        YieldToGame();
      }
      CloseHandle(f);
      ++files;
    }
    return true;
  };
  const std::filesystem::path exe = ExeDir();
  // Paquetes descargables: el juego los consulta al pulsar START y al cargar la partida.
  std::vector<std::filesystem::path> extra;
  {
    std::lock_guard lock(g_extra_mutex);
    extra = g_extra_dirs;
  }
  std::vector<std::function<bool()>> tasks;
  {
    std::lock_guard lock(g_extra_mutex);
    tasks = g_tasks;
  }
  // Lo que la preparación espera: archivos del port, texturas HD y los bloques que el juego leyó en otras partidas.
  {
    uint64_t total = DirBytes(exe / "traduccion") + DirBytes(exe / "cache" / "vk-shaders") +
                     DirBytes(exe / "cache-seed") + DirBytes(exe / "remaster");
    for (const auto& dir : extra) total += DirBytes(dir);
    for (uint32_t b : previous)
      total += std::min<uint64_t>(kBlock, size - (uint64_t(b) << kBlockShift));
    g_prog_total = total;
  }
  stopped = !warm_dir(exe / "traduccion");
  for (const auto& dir : extra)
    if (!stopped) stopped = !warm_dir(dir);
  if (!stopped) stopped = !warm_dir(exe / "cache" / "vk-shaders") || !warm_dir(exe / "cache-seed");
  for (auto& task : tasks)
    if (!stopped) stopped = !task();
  // Sin tarea del port para las texturas HD, al menos quedan en la caché del sistema.
  if (!stopped && tasks.empty()) stopped = !warm_dir(exe / "remaster");
  size_t hot = 0;
  for (uint32_t b : previous) {
    if (stopped || !read(b)) { stopped = true; break; }
    ++hot;
  }
  g_fg_reached = true;
  REXLOG_INFO("AC6 disco: preparación leída ({:.0f} MB en {:.1f} s)", g_prog_done.load() / 1048576.0,
              std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());
  for (uint32_t b = 0; !stopped && b < blocks; ++b)
    if (!read(b)) stopped = true;
  CloseHandle(file);
  REXLOG_INFO("AC6 disco: {} archivos del port precargados ({:.0f} MB)", files, file_bytes / 1048576.0);
  const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
  if (stopped)
    REXLOG_WARN("AC6 disco: precarga detenida por falta de memoria libre ({:.0f} de {:.0f} MB en {:.1f} s)",
                read_bytes / 1048576.0, size / 1048576.0, secs);
  else
    REXLOG_INFO("AC6 disco: imagen precargada, {:.0f} MB en {:.1f} s ({:.0f} MB/s; {} bloques de partidas anteriores primero)",
                read_bytes / 1048576.0, secs, read_bytes / 1048576.0 / std::max(secs, 0.001), hot);
  // Sigue guardando lo que el juego pida durante la partida.
  for (;;) {
    std::this_thread::sleep_for(std::chrono::seconds(30));
    SaveList(previous);
  }
}
#endif

}  // namespace

void AddDiscPreloadTask(std::function<bool()> task) {
  std::lock_guard lock(g_extra_mutex);
  g_tasks.push_back(std::move(task));
}

void DiscPreloadYield() { YieldToGame(); }

void DiscPreloadNoteProgress(uint64_t bytes) { g_prog_done += bytes; }

void SetDiscPreloadForeground(bool foreground) { g_foreground.store(foreground); }

bool DiscPreloadProgress(uint64_t& done, uint64_t& total) {
  done = g_prog_done.load(std::memory_order_relaxed);
  total = g_prog_total.load(std::memory_order_relaxed);
  return !S().started.load() || g_fg_reached.load();
}

void DiscWaitGameReadIdle(int max_ms) {
  for (int waited = 0; waited < max_ms && NowMs() - g_last_game_read.load(std::memory_order_relaxed) < kYield.count();
       waited += 25)
    std::this_thread::sleep_for(std::chrono::milliseconds(25));
}

bool DiscPreloadHasRoom(uint64_t bytes) {
#if defined(_WIN32)
  const uint64_t reserve = uint64_t(std::max(512, REXCVAR_GET(ac6_disc_preload_reserve_mb))) << 20;
  return AvailableBytes() >= reserve + bytes;
#else
  (void)bytes;
  return true;
#endif
}

void SetBackgroundEfficiency() {
#if defined(_WIN32)
  THREAD_POWER_THROTTLING_STATE state{};
  state.Version = THREAD_POWER_THROTTLING_CURRENT_VERSION;
  state.ControlMask = THREAD_POWER_THROTTLING_EXECUTION_SPEED;
  state.StateMask = THREAD_POWER_THROTTLING_EXECUTION_SPEED;
  SetThreadInformation(GetCurrentThread(), ThreadPowerThrottling, &state, sizeof(state));  // sin efecto antes de Win10 1709
#endif
}

void SetDiscPreloadPaused(bool paused) { g_paused.store(paused, std::memory_order_relaxed); }

std::filesystem::path g_image_path;

std::filesystem::path DiscPreloadImagePath() { return g_image_path; }

void StartDiscPreload(const std::filesystem::path& iso, size_t size) {
  State& s = S();
  g_image_path = iso;
  if (!REXCVAR_GET(ac6_disc_preload) || !size || s.started.exchange(true)) return;
  {
    std::lock_guard lock(s.mutex);
    s.touched.assign((size + kBlock - 1) >> kBlockShift, 0);
  }
#if defined(_WIN32)
  std::thread(Run, iso, size).detach();
#else
  (void)iso;
#endif
}

void AddDiscPreloadDir(const std::filesystem::path& dir) {
  std::lock_guard lock(g_extra_mutex);
  g_extra_dirs.push_back(dir);
}

void NoteDiscRead(size_t offset, size_t length) {
  State& s = S();
  if (!s.started.load(std::memory_order_relaxed) || !length) return;
  g_last_game_read.store(NowMs(), std::memory_order_relaxed);
  const size_t first = offset >> kBlockShift, last = (offset + length - 1) >> kBlockShift;
  std::lock_guard lock(s.mutex);
  for (size_t b = first; b <= last && b < s.touched.size(); ++b) {
    if (s.touched[b]) continue;
    s.touched[b] = 1;
    s.order.push_back(uint32_t(b));
    s.dirty.store(true, std::memory_order_relaxed);
  }
}

}  // namespace rex::filesystem
