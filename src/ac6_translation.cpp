// Traducción al español neutro integrada en el port (trabajo propio).
//
// El disco de EE. UU. muestra siempre el inglés, sea cual sea el idioma de consola.
// Con «Español» (user_language = 5) se carga el paquete traduccion/es-419/ac6_es419.pak,
// que trae una DATA.TBL parcheada y las entradas reconstruidas con las variantes
// inglesas de cada bloque traducidas. Aquí se sirve esa tabla al leer DATA.TBL y,
// al leer DATA01.PAC más allá de su final, los datos del paquete. El disco no se
// modifica. Si la DATA.TBL del disco no es la esperada, la traducción se apaga.
//
// Formato del paquete (little endian):
//   "AC6TR001", u32 tam_tabla, u32 entradas, u64 base, u64 tam_datos,
//   32 bytes SHA-256 de la DATA.TBL original, relleno a 16, tabla,
//   relleno a 0x1000, datos (desplazamiento en DATA01.PAC = base + posición).

#include "ac6_translation.h"

#include "ac6_aircraft_mods.h"

#include <rex/cvar.h>
#include <rex/crypto/sha256.h>
#include <rex/logging.h>
#include <rex/system/flags.h>
#include <rex/system/xfile.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <thread>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#if defined(_WIN32)
#  define WIN32_LEAN_AND_MEAN
#  include <windows.h>
#endif

REXCVAR_DEFINE_BOOL(ac6_translation, true, "AC6/Idioma",
                    "Con el idioma Español (user_language = 5), usar la traducción propia al "
                    "español neutro en vez del texto de España del disco");
REXCVAR_DEFINE_STRING(ac6_translation_file, "traduccion/es-419/ac6_es419.pak", "AC6/Idioma",
                      "Paquete de la traducción, relativo a la carpeta del juego");

namespace ac6::translation {
using rex::X_STATUS;
namespace {

constexpr uint32_t kSpanish = 5;

struct State {
  std::mutex mutex;
  bool enabled = false;
  bool verified = false;   // DATA.TBL del disco comprobada
  bool rejected = false;
  std::vector<uint8_t> tbl;
  std::vector<uint8_t> served_tbl;  // tabla que ve el juego: traducción (o disco) + aviones adicionales
  bool tbl_ready = false;
  std::string orig_tbl_sha;  // hex
  uint64_t base = 0;
  uint64_t data_size = 0;
  uint64_t data_offset = 0;  // en el archivo del paquete
  std::FILE* pak = nullptr;
  std::filesystem::path pak_path;
  // Los datos del paquete enteros en memoria. Se leen en segundo plano al arrancar; hasta entonces se
  // sirven del archivo. Antes cada lectura iba al disco bajo el candado: con el juego en un disco mecánico,
  // las del menú y las del audio se esperaban entre sí (tirones de 70-150 ms y cortes de sonido).
  std::vector<uint8_t> ram;
  std::atomic<bool> ram_ready{false};
};

State& S() {
  static State s;
  return s;
}

bool ContainsCi(std::string_view hay, std::string_view needle) {
  if (needle.size() > hay.size()) return false;
  for (size_t i = 0; i + needle.size() <= hay.size(); ++i) {
    size_t j = 0;
    for (; j < needle.size(); ++j) {
      if (std::tolower(static_cast<unsigned char>(hay[i + j])) !=
          std::tolower(static_cast<unsigned char>(needle[j]))) {
        break;
      }
    }
    if (j == needle.size()) return true;
  }
  return false;
}

std::filesystem::path ExeDir() {
#if defined(_WIN32)
  wchar_t buffer[MAX_PATH * 2] = {};
  const DWORD len = GetModuleFileNameW(nullptr, buffer, static_cast<DWORD>(std::size(buffer)));
  if (len > 0 && len < std::size(buffer)) {
    return std::filesystem::path(buffer).parent_path();
  }
#endif
  std::error_code ec;
  return std::filesystem::current_path(ec);
}

std::string Hex(const uint8_t* p, size_t n) {
  static const char* d = "0123456789abcdef";
  std::string s;
  for (size_t i = 0; i < n; ++i) {
    s.push_back(d[p[i] >> 4]);
    s.push_back(d[p[i] & 15]);
  }
  return s;
}

template <typename T>
T Le(const uint8_t* p) {
  T v{};
  std::memcpy(&v, p, sizeof(T));
  return v;
}

bool LoadPackage(State& s) {
  std::filesystem::path p = REXCVAR_GET(ac6_translation_file);
  if (p.is_relative()) p = ExeDir() / p;
  s.pak_path = p;
  std::FILE* f = nullptr;
#if defined(_WIN32)
  f = _wfopen(p.wstring().c_str(), L"rb");
#else
  f = std::fopen(p.string().c_str(), "rb");
#endif
  if (!f) {
    REXLOG_ERROR("AC6 idioma: no está el paquete de traducción {}; se usa el texto del disco",
                 p.string());
    return false;
  }
  uint8_t head[64] = {};
  if (std::fread(head, 1, sizeof(head), f) != sizeof(head) ||
      std::memcmp(head, "AC6TR001", 8) != 0) {
    REXLOG_ERROR("AC6 idioma: paquete de traducción no válido: {}", p.string());
    std::fclose(f);
    return false;
  }
  const uint32_t tbl_size = Le<uint32_t>(head + 8);
  const uint32_t entries = Le<uint32_t>(head + 12);
  s.base = Le<uint64_t>(head + 16);
  s.data_size = Le<uint64_t>(head + 24);
  s.orig_tbl_sha = Hex(head + 32, 32);
  s.tbl.resize(tbl_size);
  const uint64_t tbl_off = 64;
  std::fseek(f, static_cast<long>(tbl_off), SEEK_SET);
  if (std::fread(s.tbl.data(), 1, tbl_size, f) != tbl_size) {
    REXLOG_ERROR("AC6 idioma: paquete de traducción incompleto: {}", p.string());
    std::fclose(f);
    return false;
  }
  s.data_offset = (tbl_off + tbl_size + 0xFFF) & ~uint64_t(0xFFF);
  s.pak = f;
  REXLOG_ERROR("AC6 idioma: español neutro (es-419), {} entradas traducidas, {:.1f} MB",
               entries, s.data_size / 1048576.0);
  return true;
}

// Lee del paquete el tramo [off, off+len) de la zona virtual de DATA01.PAC.
size_t ReadVirtual(State& s, uint8_t* dst, size_t len, uint64_t off) {
  if (off < s.base) return 0;
  const uint64_t rel = off - s.base;
  if (rel >= s.data_size) return 0;
  const size_t n = static_cast<size_t>(std::min<uint64_t>(len, s.data_size - rel));
  if (s.ram_ready.load(std::memory_order_acquire)) {
    std::memcpy(dst, s.ram.data() + rel, n);
    return n;
  }
#if defined(_WIN32)
  _fseeki64(s.pak, static_cast<int64_t>(s.data_offset + rel), SEEK_SET);
#else
  fseeko(s.pak, static_cast<off_t>(s.data_offset + rel), SEEK_SET);
#endif
  return std::fread(dst, 1, n, s.pak);
}

// Lee el disco [off, off+len) y rellena con ceros lo que pase de su final.
void ReadReal(rex::filesystem::File* file, uint8_t* dst, size_t len, uint64_t off) {
  size_t n = 0;
  file->ReadSync(std::span<uint8_t>(dst, len), static_cast<size_t>(off), &n);
  if (n < len) std::memset(dst + n, 0, len - n);
}

// Prepara la tabla que se sirve: la de la traducción o la del disco, más las filas de los aviones
// adicionales. Cada capa comprueba que se hizo para esta DATA.TBL del disco.
void PrepareTable(State& s, rex::filesystem::File* file) {
  std::vector<uint8_t> orig(std::max<size_t>(s.tbl.size(), 1 << 16));
  size_t n = 0;
  file->ReadSync(std::span<uint8_t>(orig.data(), orig.size()), 0, &n);
  orig.resize(n);
  const std::string sha =
      rex::crypto::sha256(std::string_view(reinterpret_cast<const char*>(orig.data()), n));
  if (s.enabled && !s.rejected) {
    if (n != s.tbl.size() || sha != s.orig_tbl_sha) {
      REXLOG_ERROR("AC6 idioma: la DATA.TBL del disco no coincide con la del paquete; "
                   "traducción desactivada (sha {} esperado {})",
                   sha, s.orig_tbl_sha);
      s.rejected = true;
    } else {
      s.verified = true;
    }
  }
  if (ac6::aircraft_mods::Enabled() && sha != ac6::aircraft_mods::DiscTblSha()) {
    REXLOG_ERROR("AC6 aviones adicionales: la DATA.TBL del disco no es la esperada; mod desactivado");
    ac6::aircraft_mods::Reject();
  }
  s.served_tbl = s.verified ? s.tbl : orig;
  ac6::aircraft_mods::PatchTbl(s.served_tbl);
  s.tbl_ready = true;
}

bool ReadOverride(const std::string& path, rex::filesystem::File* file, uint8_t* dst,
                  size_t length, uint64_t offset, size_t* bytes_read, X_STATUS* result) {
  State& s = S();
  const bool is_tbl = ContainsCi(path, "DATA.TBL");
  const bool is_pac01 = !is_tbl && ContainsCi(path, "DATA01.PAC");
  if (!is_tbl && !is_pac01) return false;
  std::lock_guard<std::mutex> lock(s.mutex);

  if (is_tbl) {
    if (!s.tbl_ready) PrepareTable(s, file);
    if (offset >= s.served_tbl.size()) {
      *bytes_read = 0;
      *result = X_STATUS_END_OF_FILE;
      return true;
    }
    const size_t n = static_cast<size_t>(std::min<uint64_t>(length, s.served_tbl.size() - offset));
    std::memcpy(dst, s.served_tbl.data() + offset, n);
    *bytes_read = n;
    *result = X_STATUS_SUCCESS;
    return true;
  }

  // DATA01.PAC: solo interesa lo que cae en una zona virtual (traducción o aviones adicionales).
  if (!s.tbl_ready) return false;
  const bool tr = s.verified;
  const bool av = ac6::aircraft_mods::Enabled();
  const uint64_t tr_end = tr ? s.base + s.data_size : 0;
  const uint64_t av_base = ac6::aircraft_mods::Base();
  const uint64_t av_end = av ? av_base + ac6::aircraft_mods::Size() : 0;
  const uint64_t first = std::min(tr ? s.base : UINT64_MAX, av ? av_base : UINT64_MAX);
  if (offset + length <= first) return false;
  const uint64_t end = offset + length;
  uint64_t pos = offset;
  while (pos < end) {
    uint8_t* out = dst + (pos - offset);
    const size_t want = static_cast<size_t>(end - pos);
    size_t got = 0;
    if (tr && pos >= s.base && pos < tr_end) {
      got = ReadVirtual(s, out, want, pos);
    } else if (av && pos >= av_base && pos < av_end) {
      got = ac6::aircraft_mods::Read(out, want, pos);
    } else {
      // Tramo real (o hueco) hasta la siguiente zona virtual.
      uint64_t next = end;
      if (tr && s.base > pos) next = std::min(next, s.base);
      if (av && av_base > pos) next = std::min(next, av_base);
      got = static_cast<size_t>(next - pos);
      ReadReal(file, out, got, pos);
    }
    if (got == 0) break;
    pos += got;
  }
  *bytes_read = static_cast<size_t>(pos - offset);
  *result = *bytes_read ? X_STATUS_SUCCESS : X_STATUS_END_OF_FILE;
  return true;
}

}  // namespace

void Init() {
  State& s = S();
  std::lock_guard<std::mutex> lock(s.mutex);
  const bool mods = ac6::aircraft_mods::Init();
  const uint32_t lang = REXCVAR_GET(user_language);
  const bool want_tr = lang == kSpanish && REXCVAR_GET(ac6_translation);
  if (!want_tr) {
    REXLOG_ERROR("AC6 idioma: user_language={} (traducción propia {})", lang,
                 lang == kSpanish ? "desactivada" : "no aplica");
  }
  if (want_tr && LoadPackage(s)) s.enabled = true;
  if (s.enabled || mods) rex::system::SetXFileReadOverride(&ReadOverride);
  if (!s.enabled) return;
  // Copia en memoria con su propio archivo, en bloques grandes y sin el candado.
  std::thread([path = s.pak_path, offset = s.data_offset, size = s.data_size] {
    State& st = S();
#if defined(_WIN32)
    // E/S de baja prioridad: no compite con las lecturas del arranque del juego.
    SetThreadPriority(GetCurrentThread(), THREAD_MODE_BACKGROUND_BEGIN);
#endif
    std::vector<uint8_t> ram;
    try {
      ram.resize(static_cast<size_t>(size));
    } catch (...) {
      REXLOG_WARN("AC6 idioma: sin memoria para el paquete ({:.0f} MB); se lee del disco", size / 1048576.0);
      return;
    }
    std::ifstream in(path, std::ios::binary);
    in.seekg(static_cast<std::streamoff>(offset));
    const auto start = std::chrono::steady_clock::now();
    constexpr size_t kChunk = size_t(8) << 20;
    for (size_t done = 0; done < ram.size() && in;) {
      const size_t n = std::min(kChunk, ram.size() - done);
      in.read(reinterpret_cast<char*>(ram.data() + done), static_cast<std::streamsize>(n));
      done += static_cast<size_t>(in.gcount());
      if (done < ram.size() && !in) {
        REXLOG_WARN("AC6 idioma: no se pudo copiar el paquete a memoria; se lee del disco");
        return;
      }
    }
    {
      std::lock_guard<std::mutex> lock(st.mutex);
      st.ram = std::move(ram);
      st.ram_ready.store(true, std::memory_order_release);
    }
    REXLOG_INFO("AC6 idioma: paquete en memoria ({:.0f} MB en {:.0f} ms)", size / 1048576.0,
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
  }).detach();
}

bool Active() {
  State& s = S();
  std::lock_guard<std::mutex> lock(s.mutex);
  return s.enabled && !s.rejected;
}

}  // namespace ac6::translation
