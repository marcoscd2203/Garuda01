// AC6 Vulkan, paso 10: traducción de shaders (ver ac6_vk_shaders.h). Código propio.

#include "ac6_vk_shaders.h"

#include "../ac6_native_state.h"

#include "xenos_pch.h"
#include <shader_recompiler.h>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <unknwn.h>  // IUnknown para dxcapi.h (con WIN32_LEAN_AND_MEAN no viene)
#include <dxcapi.h>
#include <compressapi.h>
#pragma comment(lib, "cabinet.lib")

#include <rex/cvar.h>
#include <rex/logging.h>

#include <fmt/format.h>
#include <xxhash.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <filesystem>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <unordered_map>
#include <unordered_set>

REXCVAR_DECLARE(bool, ac6_fix_dof);
REXCVAR_DECLARE(bool, ac6_vk_pipelines_only);
REXCVAR_DECLARE(bool, ac6_fix_water_line);
REXCVAR_DECLARE(bool, ac6_fullres_effects);
REXCVAR_DEFINE_INT32(ac6_vk_shader_threads, 0, "AC6/Vulkan",
                     "Hilos que traducen los shaders del juego a SPIR-V (paso 10)");
REXCVAR_DEFINE_STRING(ac6_vk_shader_dump, "", "AC6/Vulkan", "Depuración: carpeta donde dejar el HLSL de cada shader traducido (y sin caché)");
REXCVAR_DEFINE_STRING(ac6_vk_shader_override, "", "AC6/Vulkan", "Depuración: carpeta con HLSL (p/v + hash) que sustituye al traducido");
REXCVAR_DEFINE_BOOL(ac6_fix_flare_flicker, true, "AC6/Fixes",
                    "Destellos y luces del hangar: visibilidad gradual en lugar de todo o nada (parpadeaban)");
REXCVAR_DEFINE_STRING(ac6_vk_shader_cache, "cache/vk-shaders", "AC6/Vulkan",
                      "Carpeta de la caché de SPIR-V (vacío = sin caché en disco)");
REXCVAR_DEFINE_STRING(ac6_vk_shader_blobs, "", "AC6/Vulkan",
                      "Compilador: archivo con los shaders sacados del disco (generar.py, paso shaders); con "
                      "ac6_vk_pipelines_only se traducen a la caché antes de crear los pipelines, sin arrancar el juego");

namespace ac6::vk::shaders {
namespace {

// Versión de nuestra copia del traductor: cambia el nombre de los ficheros de la caché cuando
// cambia lo que se genera (2: interpolantes ampliados, entradas sin repetir, 64 registros).
constexpr int kTranslatorVersion = 23;  // 23: índice de vfetch con margen 0,0005 (21-22: pruebas con rcp truncado y 0,001); 8: vértices en crudo, co-emisión, CondExec, signos
//  // 7: + texturas usadas
//  // 5: entradas de vértice tras el SPIR-V; 6: + posiciones

// shader_common.h de XenosRecomp como texto (lo genera CMake).
constexpr const char kCommonInclude[] =
#include "ac6_xenos_common.inc"
    ;

struct Job {
  uint64_t hash;
  bool pixel;
  uint32_t object = 0;
  std::vector<uint8_t> blob;  // parte virtual + física, como un contenedor de XDK
};

std::mutex g_mutex;
std::condition_variable g_cv, g_idle_cv;
std::deque<Job> g_jobs;
std::unordered_map<uint32_t, uint64_t> g_objects;  // paso 12: objeto shader del juego -> hash
std::unordered_set<uint64_t> g_known;  // encolados o hechos
std::unordered_map<uint64_t, std::shared_ptr<const Translated>> g_done;
// Cargados del disco o del pack antes de que el juego cree el shader (para precrear pipelines). Sin el
// contenedor del juego les falta fetch_dst, así que solo los ve Find (pipelines), no los draws.
std::unordered_map<uint64_t, std::shared_ptr<const Translated>> g_preloaded;
std::vector<std::thread> g_threads;
uint32_t g_busy = 0;
bool g_stop = false;
bool g_started = false;

HMODULE g_dxc_module = nullptr;
DxcCreateInstanceProc g_dxc_create = nullptr;

std::atomic<uint64_t> g_submitted{0}, g_duplicates{0}, g_invalid{0}, g_disk_hits{0},
    g_translated{0}, g_failed{0}, g_translate_us{0};
std::atomic<int> g_failure_dumps{0};
// Sube cada vez que hay un shader nuevo disponible (traducido o leído de la caché): los hilos que esperan
// shaders para crear pipelines solo vuelven a mirar su lista cuando cambia.
std::atomic<uint64_t> g_generation{0};

std::filesystem::path ExeDir() {
  wchar_t path[MAX_PATH];
  const DWORD n = GetModuleFileNameW(nullptr, path, MAX_PATH);
  return std::filesystem::path(std::wstring(path, n)).parent_path();
}

// Carpeta de la caché; una ruta relativa va junto al exe (no depende del directorio actual).
std::filesystem::path CacheDir() {
  const std::string dir = REXCVAR_GET(ac6_vk_shader_cache);
  if (dir.empty()) return {};
  const std::filesystem::path p = std::filesystem::u8path(dir);
  return p.is_absolute() ? p : ExeDir() / p;
}

bool LoadDxc() {
  if (g_dxc_create) return true;
  g_dxc_module = LoadLibraryW((ExeDir() / L"dxcompiler.dll").c_str());
  if (!g_dxc_module) {
    // Sin la DLL junto al exe, la del SDK de Vulkan (equipos de desarrollo).
    if (const char* sdk = std::getenv("VULKAN_SDK"))
      g_dxc_module = LoadLibraryW((std::filesystem::u8path(sdk) / L"Bin" / L"dxcompiler.dll").c_str());
  }
  if (!g_dxc_module) return false;
  g_dxc_create = reinterpret_cast<DxcCreateInstanceProc>(
      reinterpret_cast<void*>(GetProcAddress(g_dxc_module, "DxcCreateInstance")));
  return g_dxc_create != nullptr;
}

// HLSL -> SPIR-V con los argumentos de XenosRecomp (dxc_compiler.cpp), sin firma DXIL.
bool CompileSpirv(IDxcCompiler3* dxc, const std::string& hlsl, bool pixel,
                  std::vector<uint32_t>& out, std::string& errors) {
  DxcBuffer source{hlsl.data(), hlsl.size(), DXC_CP_UTF8};
  std::vector<const wchar_t*> args = {pixel ? L"-T ps_6_0" : L"-T vs_6_0",
                                      L"-HV 2021",
                                      L"-all-resources-bound",
                                      L"-spirv",
                                      L"-fvk-use-dx-layout",
                                      L"-Qstrip_debug"};
  if (!pixel) args.push_back(L"-fvk-invert-y");
  IDxcResult* result = nullptr;
  if (FAILED(dxc->Compile(&source, args.data(), uint32_t(args.size()), nullptr,
                          IID_PPV_ARGS(&result))) ||
      !result)
    return false;
  HRESULT status = E_FAIL;
  result->GetStatus(&status);
  bool ok = false;
  if (SUCCEEDED(status)) {
    IDxcBlob* object = nullptr;
    if (SUCCEEDED(result->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(&object), nullptr)) && object) {
      const size_t words = object->GetBufferSize() / 4;
      out.assign(static_cast<const uint32_t*>(object->GetBufferPointer()),
                 static_cast<const uint32_t*>(object->GetBufferPointer()) + words);
      ok = words > 5 && out[0] == 0x07230203;
      object->Release();
    }
  } else if (result->HasOutput(DXC_OUT_ERRORS)) {
    IDxcBlobUtf8* e = nullptr;
    if (SUCCEEDED(result->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(&e), nullptr)) && e) {
      errors.assign(e->GetStringPointer(), e->GetStringLength());
      e->Release();
    }
  }
  result->Release();
  return ok;
}

// Pack de shaders ya traducidos que viene con el port (cache-seed/vk-shaders.pak, herramientas/
// pack_vk_shaders.py): "AC6VKSP1", versión del traductor, número de entradas; índice {u16 largo del
// nombre, nombre, u64 posición, u32 comprimido, u32 original} y los datos (XPRESS de Windows, en crudo).
struct Pack {
  struct Entry {
    uint64_t offset;
    uint32_t packed, size;
  };
  std::mutex mutex;
  FILE* file = nullptr;
  DECOMPRESSOR_HANDLE decompressor = nullptr;
  std::unordered_map<std::string, Entry> index;
  bool tried = false;
} g_pack;

void OpenPack() {
  std::lock_guard lock(g_pack.mutex);
  if (g_pack.tried) return;
  g_pack.tried = true;
  FILE* f = _wfopen(PackFile().c_str(), L"rb");
  if (!f) return;
  uint64_t magic = 0;
  uint32_t head[2] = {};
  bool ok = std::fread(&magic, 8, 1, f) == 1 && magic == 0x3150534B56364341ull && std::fread(head, 4, 2, f) == 2;
  if (ok && head[0] != uint32_t(kTranslatorVersion)) {
    REXLOG_WARN("AC6 VK shaders: el pack es de la versión {} del traductor (esta es la {}); no se usa", head[0],
                kTranslatorVersion);
    ok = false;
  }
  for (uint32_t i = 0; ok && i < head[1]; ++i) {
    uint16_t n = 0;
    std::string name;
    Pack::Entry e{};
    ok = std::fread(&n, 2, 1, f) == 1 && n < 256;
    if (ok) {
      name.resize(n);
      ok = std::fread(name.data(), 1, n, f) == n && std::fread(&e.offset, 8, 1, f) == 1 &&
           std::fread(&e.packed, 4, 1, f) == 1 && std::fread(&e.size, 4, 1, f) == 1;
    }
    if (ok) g_pack.index.emplace(std::move(name), e);
  }
  if (ok) ok = CreateDecompressor(COMPRESS_ALGORITHM_XPRESS_HUFF | COMPRESS_RAW, nullptr, &g_pack.decompressor);
  if (!ok) {
    g_pack.index.clear();
    std::fclose(f);
    return;
  }
  g_pack.file = f;
  REXLOG_WARN("AC6 VK shaders: pack con {} shaders traducidos", g_pack.index.size());
}

bool ReadPacked(const std::string& name, std::vector<uint32_t>& data) {
  OpenPack();
  std::vector<uint8_t> packed;
  Pack::Entry e{};
  {
    // Bajo el cerrojo solo la lectura del archivo; la descompresión (lo caro) va fuera, en paralelo entre hilos.
    std::lock_guard lock(g_pack.mutex);
    if (!g_pack.file) return false;
    const auto it = g_pack.index.find(name);
    if (it == g_pack.index.end() || it->second.size % 4) return false;
    e = it->second;
    packed.resize(e.packed);
    if (_fseeki64(g_pack.file, int64_t(e.offset), SEEK_SET) ||
        std::fread(packed.data(), 1, packed.size(), g_pack.file) != packed.size())
      return false;
  }
  // Un descompresor por hilo: el de la Compression API no admite llamadas a la vez.
  struct Decomp {
    DECOMPRESSOR_HANDLE h = nullptr;
    ~Decomp() {
      if (h) CloseDecompressor(h);
    }
  };
  thread_local Decomp d;
  if (!d.h && !CreateDecompressor(COMPRESS_ALGORITHM_XPRESS_HUFF | COMPRESS_RAW, nullptr, &d.h)) return false;
  data.resize(e.size / 4);
  SIZE_T got = 0;
  return Decompress(d.h, packed.data(), packed.size(), data.data(), e.size, &got) && got == e.size;
}

bool LoadWords(const std::filesystem::path& p, std::vector<uint32_t>& data) {
  FILE* f = _wfopen(p.c_str(), L"rb");
  if (!f) return false;
  std::fseek(f, 0, SEEK_END);
  const long size = std::ftell(f);
  std::fseek(f, 0, SEEK_SET);
  bool ok = size > 8 && size % 4 == 0;
  if (ok) {
    data.resize(size_t(size) / 4);
    ok = std::fread(data.data(), 4, data.size(), f) == data.size();
  }
  std::fclose(f);
  return ok;
}

bool ParseWords(const std::vector<uint32_t>& data, std::vector<uint32_t>& out, uint32_t& spec_mask,
                std::vector<VertexInput>& inputs, std::vector<TextureUse>& textures,
                std::vector<uint32_t>& fetches) {
  bool ok = true;
  {
    // v5: máscara de constantes de especialización, palabras de SPIR-V, SPIR-V, número de
    // entradas de vértice y cada entrada en 6 palabras.
    if (ok && data.size() >= 3) {
      spec_mask = data[0];
      const size_t words = data[1];
      ok = 2 + words + 1 <= data.size();
      if (ok) {
        out.assign(data.begin() + 2, data.begin() + 2 + words);
        const size_t n = data[2 + words];
        const size_t tex_at = 3 + words + 8 * n;
        ok = !out.empty() && out[0] == 0x07230203 && tex_at < data.size() &&
             tex_at + 1 + data[tex_at] < data.size();
        inputs.clear();
        for (size_t i = 0; ok && i < n; ++i) {
          const uint32_t* w = &data[3 + words + 8 * i];
          inputs.push_back({w[0], w[1], w[2], w[3], w[4], uint8_t(w[5] & 1), uint8_t((w[5] >> 1) & 1),
                            uint8_t((w[5] >> 2) & 1), uint8_t(w[5] >> 8), w[6], w[7]});
        }
        fetches.clear();
        if (ok) {
          const size_t at = tex_at + 1 + data[tex_at];
          ok = at + 1 + data[at] == data.size();
          if (ok) fetches.assign(data.begin() + at + 1, data.end());
        }
        textures.clear();
        for (size_t i = 0; ok && i < data[tex_at]; ++i) {
          const uint32_t v = data[tex_at + 1 + i];
          textures.push_back({v & 0xFF, v >> 8});
        }
      }
    } else {
      ok = false;
    }
  }
  return ok;
}

// Disco (caché propia) y, si no está, el pack del port.
bool ReadCached(const std::filesystem::path& file, const std::string& name, Translated& t) {
  std::vector<uint32_t> data;
  const bool found = (!file.empty() && LoadWords(file, data)) || ReadPacked(name, data);
  return found && ParseWords(data, t.spirv, t.spec_constants_mask, t.inputs, t.textures, t.fetches);
}

void WriteFile(const std::filesystem::path& p, const Translated& t) {
  std::error_code ec;
  std::filesystem::create_directories(p.parent_path(), ec);
  const std::filesystem::path tmp = p.wstring() + L".tmp";
  FILE* f = _wfopen(tmp.c_str(), L"wb");
  if (!f) return;
  std::vector<uint32_t> d;
  d.push_back(t.spec_constants_mask);
  d.push_back(uint32_t(t.spirv.size()));
  d.insert(d.end(), t.spirv.begin(), t.spirv.end());
  d.push_back(uint32_t(t.inputs.size()));
  for (const VertexInput& in : t.inputs) {
    d.insert(d.end(), {in.location, in.fetch_slot, in.offset, in.stride, in.format,
                       uint32_t(in.is_signed) | (uint32_t(in.is_normalized) << 1) |
                           (uint32_t(in.is_uint) << 2) | (uint32_t(in.usage) << 8), in.instr, in.fetch_instr});
  }
  d.push_back(uint32_t(t.textures.size()));
  for (const TextureUse& u : t.textures) d.push_back(u.slot | (u.dimension << 8));
  d.push_back(uint32_t(t.fetches.size()));
  d.insert(d.end(), t.fetches.begin(), t.fetches.end());
  bool ok = std::fwrite(d.data(), 4, d.size(), f) == d.size();
  ok = std::fclose(f) == 0 && ok;
  if (ok) std::filesystem::rename(tmp, p, ec);
  else std::filesystem::remove(tmp, ec);
}

void DumpFailure(const Job& job, const std::string& hlsl, const std::string& errors) {
  if (g_failure_dumps.fetch_add(1) >= 400) return;
  const std::filesystem::path dir = CacheDir().empty() ? std::filesystem::path("vk-shaders-fallos")
                                                       : CacheDir() / "fallos";
  std::error_code ec;
  std::filesystem::create_directories(dir, ec);
  const std::string name = fmt::format("{:016X}", job.hash);
  if (FILE* f = _wfopen((dir / (name + ".hlsl")).c_str(), L"wb")) {
    std::fwrite(hlsl.data(), 1, hlsl.size(), f);
    std::fclose(f);
  }
  if (FILE* f = _wfopen((dir / (name + ".txt")).c_str(), L"wb")) {
    std::fwrite(errors.data(), 1, errors.size(), f);
    std::fclose(f);
  }
  if (FILE* f = _wfopen((dir / (name + ".bin")).c_str(), L"wb")) {
    std::fwrite(job.blob.data(), 1, job.blob.size(), f);
    std::fclose(f);
  }
}

// Arreglos del juego por shader (ac6_fix_*). Los arreglados llevan otro
// nombre en la caché, para poder apagarlos.
struct ShaderFix {
  const char* defines = "";
  const char* tag = "";
  bool water = false;
  bool silhouette = false;
  bool flare = false;
};
constexpr uint64_t kFlareVs = 0x9081DE69D68F03C3ull;  // carteles de luz: lee la profundidad en su centro
ShaderFix FixFor(const Job& job) {
  if (!job.pixel) {
    ShaderFix f;
    if (job.hash == kFlareVs && REXCVAR_GET(ac6_fix_flare_flicker)) {
      f.tag = "-luz";
      f.flare = true;
    }
    return f;
  }
  switch (job.hash) {
    case 0x5B35F5070D17DE4Aull:
    case 0x1C43250335D18F68ull:
      return REXCVAR_GET(ac6_fix_dof) ? ShaderFix{"#define AC6_SNAP\n", "-dof"} : ShaderFix{};
    case 0xEF7F3ED37ADF2321ull:  // exposición: 320x180 -> 64x64
      return ShaderFix{"#define AC6_HOST_TEXELS\n#define AC6_LUM 64\n", "-lum"};
    case 0x6321046E05A80524ull:  // 64 -> 16 -> 4
    case 0x12CA401D906FF774ull:  // 4 -> 1
      return ShaderFix{"#define AC6_HOST_TEXELS\n#define AC6_LUM 0\n", "-lum"};
    case 0x8C302EF48BCA2908ull:
      return REXCVAR_GET(ac6_fix_dof) ? ShaderFix{"#define AC6_DENSIFY float2(1, 0)\n", "-dof"} : ShaderFix{};
    case 0xAFAEDE040CBF2E68ull:
      return REXCVAR_GET(ac6_fix_dof) ? ShaderFix{"#define AC6_DENSIFY float2(0, 1)\n", "-dof"} : ShaderFix{};
    case 0x81D627914BB35623ull:
    case 0x562EBD5FFF1E777Eull:
      return REXCVAR_GET(ac6_fix_water_line) ? ShaderFix{"", "-agua", true} : ShaderFix{};
    case 0xFD9026E5620F72D0ull:
      return REXCVAR_GET(ac6_fullres_effects) ? ShaderFix{"", "-fx", false, true} : ShaderFix{};
  }
  return {};
}

void Translate(IDxcCompiler3* dxc, const Job& job) {
  auto t = std::make_shared<Translated>();
  t->hash = job.hash;
  t->pixel = job.pixel;
  const ShaderFix fix = FixFor(job);
  const std::filesystem::path cache = CacheDir();
  const std::string name = fmt::format("{:016X}-v{}{}.spv", job.hash, kTranslatorVersion, fix.tag);
  const std::filesystem::path file = cache.empty() ? std::filesystem::path() : cache / name;
  const std::string dump = REXCVAR_GET(ac6_vk_shader_dump);
  if (dump.empty() && REXCVAR_GET(ac6_vk_shader_override).empty() && ReadCached(file, name, *t)) {
    t->ok = true;
    g_disk_hits.fetch_add(1, std::memory_order_relaxed);
  } else {
    const auto t0 = std::chrono::steady_clock::now();
    ShaderRecompiler recompiler;
    std::string errors;
    bool translated = false;
    try {
      static const std::string vertex_include = std::string("#define AC6_VERTEX_STAGE\n") + kCommonInclude;
      const std::string pixel_include = std::string(fix.defines) + kCommonInclude;
      recompiler.recompile(job.blob.data(), job.pixel ? std::string_view(pixel_include)
                                                      : std::string_view(vertex_include));
      // Los filtros hechos a mano (pesos y lecturas) usan los texeles reales en ambos.
      if (recompiler.out.find("= getWeights2D") != std::string::npos)
        recompiler.out.insert(0, "#define AC6_HOST_TEXELS\n");
      translated = true;
    } catch (const std::exception& e) {
      errors = e.what();
      recompiler.out.resize(std::min<size_t>(recompiler.out.size(), 1 << 20));
    }
    // El juego reordena a mano los píxeles de 4x vista como 1x (1 <-> 2 de cada 4, la disposición de la
    // EDRAM). Aquí las transferencias son directas, así que ese reordenado se anula (a cualquier escala).
    auto replace = [&](const char* from, const char* to) {
      if (const size_t at = recompiler.out.find(from); at != std::string::npos)
        recompiler.out.replace(at, std::strlen(from), to);
      else
        REXLOG_WARN("AC6 VK shaders: {:016X}: no se encontró el reordenado", job.hash);
    };
    if (job.pixel && job.hash == 0xC0C77517859EBA95ull) replace("r0.xy = r1.xy + abs(r0.xy);", "r0.xy = abs(r0.xy);");
    if (job.pixel && job.hash == 0x24B2D8392DE1D3F6ull)
      replace("r0.xy = select(r1.zw == 0.0, r1.zw, r0.zw);", "r0.xy = 0.0;");
    // Efectos a resolución completa: el reductor de la silueta (2:1 fijo) escribe a 1280x720, así que la
    // máscara sale entera a esa resolución.
    if (fix.silhouette) replace("r1.xy = abs(r0.yx) * c255.xy;", "r1.xy = abs(r0.yx) * c255.xy * 0.5;");
    // Carteles de luz: el juego los enciende o apaga enteros según un solo píxel de profundidad. Con 49
    // repartidos alrededor, la luz se oculta poco a poco.
    if (fix.flare) {
      replace("r2.x = ac6Texel(tfetch2D(s17_Texture2DDescriptorIndex, s17_SamplerDescriptorIndex, r0.yx, float2(0, 0)), g_TextureInfo(17)).x;",
              "float ac6Vis = 0.0;"
              "for (int ac6Y = -3; ac6Y <= 3; ++ac6Y) for (int ac6X = -3; ac6X <= 3; ++ac6X) "
              "ac6Vis += (1.0 - r3.z) >= ac6Texel(tfetch2D(s17_Texture2DDescriptorIndex, s17_SamplerDescriptorIndex, "
              "r0.yx + float2(ac6X, ac6Y) * float2(2.0 / 1280.0, 2.0 / 720.0), float2(0, 0)), g_TextureInfo(17)).x ? 1.0 / 49.0 : 0.0;"
              "r2.x = ac6Vis > 0.0 ? -1.0 : 2.0;");
      replace("oColor0.xyzw = max(r0.xyzw, r0.xyzw);", "oColor0.xyzw = float4(r0.xyz, r0.w * ac6Vis);");
    }
    // Línea del agua: los gradientes del interpolante 4 se toman al principio, donde corre el quad entero
    // (dentro del control de flujo traducido no están definidos).
    if (fix.water) {
      std::string& o = recompiler.out;
      const std::string_view start = "\tfloat4 r4 = iTexCoord4;\n";
      const size_t decl = o.find(start);
      if (decl != std::string::npos)
        o.insert(decl + start.size(), "\tfloat4 ac6H = ddx_coarse(iTexCoord4), ac6V = ddy_coarse(iTexCoord4);\n");
      for (const char* c : {"xy", "zw"}) {
        const size_t at = o.find(fmt::format("SamplerDescriptorIndex, r4.{}, float2", c));
        const size_t line = at == std::string::npos ? at : o.rfind('\n', at);
        if (line != std::string::npos && decl != std::string::npos)
          o.insert(line + 1, fmt::format("ac6LodMode = 2; ac6GradH = float3(ac6H.{0}, 0); ac6GradV = float3(ac6V.{0}, 0);\n", c));
        else
          REXLOG_WARN("AC6 VK shaders: {:016X}: no se encontró la lectura del agua", job.hash);
      }
    }
    if (!dump.empty()) {
      std::error_code ec;
      std::filesystem::create_directories(dump, ec);
      if (FILE* df = _wfopen((std::filesystem::u8path(dump) / fmt::format("{}{:016X}-{:08X}.hlsl", job.pixel ? "p" : "v", job.hash, job.object)).c_str(), L"wb")) {
        std::fwrite(recompiler.out.data(), 1, recompiler.out.size(), df);
        std::fclose(df);
      }
    }
    if (const std::string over = REXCVAR_GET(ac6_vk_shader_override); !over.empty())
      if (FILE* of = _wfopen((std::filesystem::u8path(over) / fmt::format("{}{:016X}.hlsl", job.pixel ? "p" : "v", job.hash)).c_str(), L"rb")) {
        std::string text;
        char buf[4096];
        for (size_t n; (n = std::fread(buf, 1, sizeof(buf), of)) > 0;) text.append(buf, n);
        std::fclose(of);
        recompiler.out = text;
      }
    t->spec_constants_mask = recompiler.specConstantsMask;
    for (const auto& in : recompiler.vertexInputs)
      t->inputs.push_back({in.location, in.fetchSlot, in.offset, in.stride, in.format,
                           uint8_t(in.isSigned), uint8_t(in.isNormalized), uint8_t(in.isUint),
                           uint8_t(in.usage), in.instr, in.fetchInstr});
    t->fetches = recompiler.vertexFetches;
    for (const auto& [slot, dim] : recompiler.textureFetches) t->textures.push_back({slot, dim});
    t->ok = translated && dxc && CompileSpirv(dxc, recompiler.out, job.pixel, t->spirv, errors);
    g_translate_us.fetch_add(uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(
                                          std::chrono::steady_clock::now() - t0)
                                          .count()),
                             std::memory_order_relaxed);
    if (t->ok) {
      g_translated.fetch_add(1, std::memory_order_relaxed);
      if (!file.empty() && REXCVAR_GET(ac6_vk_shader_override).empty()) WriteFile(file, *t);
    } else {
      g_failed.fetch_add(1, std::memory_order_relaxed);
      DumpFailure(job, recompiler.out, errors);
    }
  }
  // Destino de cada vfetch sin parchear: D3D puede reordenarlas al enlazar la declaración de vértices.
  if (!job.pixel && t->ok) {
    auto be = [&](size_t at) -> uint32_t {
      return at + 4 <= job.blob.size() ? uint32_t(job.blob[at]) << 24 | uint32_t(job.blob[at + 1]) << 16 |
                                             uint32_t(job.blob[at + 2]) << 8 | job.blob[at + 3] : 0;
    };
    const size_t code = size_t(be(4)) + be(be(24));
    for (uint32_t a : t->fetches) t->fetch_dst.push_back(FetchDestination(be(code + a * 12), be(code + a * 12 + 4)));
  }
  std::lock_guard lock(g_mutex);
  g_done[job.hash] = std::move(t);
  g_preloaded.erase(job.hash);
  g_generation.fetch_add(1, std::memory_order_release);
}

void Worker() {
  SetThreadDescription(GetCurrentThread(), L"AC6 VK shaders");
  // En la precarga del compilador no hay juego al que dejar CPU: prioridad normal.
  SetThreadPriority(GetCurrentThread(), REXCVAR_GET(ac6_vk_pipelines_only) ? THREAD_PRIORITY_NORMAL : THREAD_PRIORITY_BELOW_NORMAL);
  IDxcCompiler3* dxc = nullptr;
  if (g_dxc_create) g_dxc_create(CLSID_DxcCompiler, IID_PPV_ARGS(&dxc));
  for (;;) {
    Job job;
    {
      std::unique_lock lock(g_mutex);
      g_cv.wait(lock, [] { return g_stop || !g_jobs.empty(); });
      if (g_stop) break;
      job = std::move(g_jobs.front());
      g_jobs.pop_front();
      ++g_busy;
    }
    Translate(dxc, job);
    {
      std::lock_guard lock(g_mutex);
      --g_busy;
    }
    g_idle_cv.notify_all();
  }
  if (dxc) dxc->Release();
}

uint32_t U32(const uint8_t* base, uint32_t a) {
  uint32_t v;
  std::memcpy(&v, base + a, 4);
  return _byteswap_ulong(v);
}

}  // namespace

std::filesystem::path PipelineCacheFile() {
  const auto dir = CacheDir();
  return dir.empty() ? dir : dir / "pipelines.bin";
}
std::filesystem::path PipelineSeedFile() { return ExeDir() / "cache-seed" / "vk-pipelines.bin"; }
std::filesystem::path PackFile() { return ExeDir() / "cache-seed" / "vk-shaders.pak"; }

bool Preload(uint64_t hash, bool pixel) {
  {
    std::lock_guard lock(g_mutex);
    if (g_done.count(hash) || g_preloaded.count(hash)) return true;
  }
  if (!REXCVAR_GET(ac6_vk_shader_dump).empty() || !REXCVAR_GET(ac6_vk_shader_override).empty()) return false;
  Job job{hash, pixel};
  const std::string name = fmt::format("{:016X}-v{}{}.spv", hash, kTranslatorVersion, FixFor(job).tag);
  const std::filesystem::path cache = CacheDir();
  auto t = std::make_shared<Translated>();
  t->hash = hash;
  t->pixel = pixel;
  t->ok = ReadCached(cache.empty() ? cache : cache / name, name, *t);
  if (!t->ok) return false;
  std::lock_guard lock(g_mutex);
  if (!g_done.count(hash) && g_preloaded.emplace(hash, std::move(t)).second)
    g_generation.fetch_add(1, std::memory_order_release);
  return true;
}

uint64_t Generation() { return g_generation.load(std::memory_order_acquire); }

bool Start() {
  std::lock_guard lock(g_mutex);
  if (g_started) return g_dxc_create != nullptr;
  g_started = true;
  g_stop = false;
  const bool dxc = LoadDxc();
  const int asked = REXCVAR_GET(ac6_vk_shader_threads);
  const int n = std::clamp(asked > 0 ? asked : int(std::thread::hardware_concurrency()) / 2, 2, 16);
  for (int i = 0; i < n; ++i) g_threads.emplace_back(Worker);
  REXLOG_WARN("AC6 VK shaders: {} hilos de traducción; DXC {}; caché {}", n,
              dxc ? "cargado" : "NO encontrado (dxcompiler.dll)",
              CacheDir().empty() ? std::string("desactivada") : CacheDir().string());
  return dxc;
}

void Stop() {
  {
    std::lock_guard lock(g_mutex);
    if (!g_started) return;
    g_stop = true;
  }
  g_cv.notify_all();
  for (auto& t : g_threads)
    if (t.joinable()) t.join();
  g_threads.clear();
  std::lock_guard lock(g_mutex);
  g_jobs.clear();
  g_started = false;
}

uint64_t Submit(bool pixel, uint32_t object, const uint8_t* base) {
  if (!object) return 0;
  // Parte virtual del contenedor dentro del objeto y microcódigo físico (ac6_native_state.h).
  const uint32_t header = object + (pixel ? native::kPsHeader : native::kVsHeader);
  const uint32_t physical = U32(base, object + (pixel ? native::kPsLiteralBase : native::kVsLiteralBase));
  const uint32_t flags = U32(base, header), virtual_size = U32(base, header + 4),
                 physical_size = U32(base, header + 8), constant_table = U32(base, header + 16),
                 definitions = U32(base, header + 20), shader = U32(base, header + 24);
  const bool valid = (flags & 0xFFFFFF00) == 0x102A1100 && ((flags & 1) == 0) == pixel &&
                     virtual_size >= 36 && virtual_size <= 0x10000 && physical_size &&
                     physical_size <= 0x40000 && physical && constant_table &&
                     constant_table < virtual_size && definitions < virtual_size &&
                     shader && shader < virtual_size;
  g_submitted.fetch_add(1, std::memory_order_relaxed);
  if (!valid) {
    if (g_invalid.fetch_add(1, std::memory_order_relaxed) < 4)
      REXLOG_WARN("AC6 VK shaders: contenedor no válido en el objeto {} 0x{:08X}: flags 0x{:08X}, "
                  "virtual {}, físico {} en 0x{:08X}, tablas {}/{}/{}",
                  pixel ? "PS" : "VS", object, flags, virtual_size, physical_size, physical,
                  constant_table, definitions, shader);
    return 0;
  }
  Job job;
  job.pixel = pixel;
  job.object = object;
  job.blob.resize(size_t(virtual_size) + physical_size);
  std::memcpy(job.blob.data(), base + header, virtual_size);
  std::memcpy(job.blob.data() + virtual_size, base + physical, physical_size);
  job.hash = XXH3_64bits(job.blob.data(), job.blob.size());
  const uint64_t hash = job.hash;
  {
    std::lock_guard lock(g_mutex);
    g_objects[object] = hash;
    if (!g_started || !g_known.insert(hash).second) {
      if (g_started) g_duplicates.fetch_add(1, std::memory_order_relaxed);
      return hash;
    }
    g_jobs.push_back(std::move(job));
  }
  g_cv.notify_one();
  return hash;
}

void DropPreloaded() {
  std::lock_guard lock(g_mutex);
  g_preloaded.clear();
}

size_t TranslateBlobs(const std::filesystem::path& file) {
  const auto t0 = std::chrono::steady_clock::now();
  FILE* f = _wfopen(file.c_str(), L"rb");
  if (!f) {
    REXLOG_ERROR("AC6 VK shaders del disco: no se pudo abrir {}", file.string());
    return 0;
  }
  char magic[8] = {};
  uint32_t count = 0;
  if (std::fread(magic, 1, 8, f) != 8 || std::memcmp(magic, "AC6VKBL1", 8) != 0 || std::fread(&count, 4, 1, f) != 1) {
    std::fclose(f);
    REXLOG_ERROR("AC6 VK shaders del disco: {} no es un archivo de shaders", file.string());
    return 0;
  }
  size_t queued = 0, bad = 0;
  for (uint32_t i = 0; i < count; ++i) {
    uint64_t hash = 0;
    uint32_t flags = 0, size = 0;
    if (std::fread(&hash, 8, 1, f) != 1 || std::fread(&flags, 4, 1, f) != 1 || std::fread(&size, 4, 1, f) != 1 ||
        size < 36 || size > 0x60000)
      break;
    Job job;
    job.hash = hash;
    job.pixel = (flags & 1) != 0;
    job.blob.resize(size);
    if (std::fread(job.blob.data(), 1, size, f) != size) break;
    // El mismo hash que calcula el juego al crear el shader (Submit): si no, el archivo no vale.
    if (XXH3_64bits(job.blob.data(), job.blob.size()) != hash) {
      ++bad;
      continue;
    }
    {
      std::lock_guard lock(g_mutex);
      if (!g_started || !g_known.insert(hash).second) continue;
      g_jobs.push_back(std::move(job));
    }
    g_cv.notify_one();
    ++queued;
  }
  std::fclose(f);
  {
    std::unique_lock lock(g_mutex);
    g_idle_cv.wait(lock, [] { return g_jobs.empty() && g_busy == 0; });
  }
  size_t ok = 0;
  {
    std::lock_guard lock(g_mutex);
    for (const auto& [h, t] : g_done) ok += t && t->ok ? 1 : 0;
    // Ya están en la caché en disco: los pipelines los vuelven a leer de allí (menos memoria).
    g_done.clear();
  }
  const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
  REXLOG_ERROR("AC6 VK shaders del disco: {} de {} traducidos en {:.1f} s ({} ya estaban en la caché, {} fallidos, {} con "
               "hash distinto)", ok, count, secs, g_disk_hits.load(), queued - ok, bad);
  // Marca para generar.py: con esta versión del traductor, el disco ya está traducido en esta instalación.
  if (const auto dir = CacheDir(); !dir.empty() && ok && g_disk_hits.load() < ok) {
    if (FILE* m = _wfopen((dir / fmt::format("desde-disco-v{}.txt", kTranslatorVersion)).c_str(), L"wb")) {
      const std::string text = fmt::format("{} de {} shaders del disco traducidos en {:.1f} s\n", ok, count, secs);
      std::fwrite(text.data(), 1, text.size(), m);
      std::fclose(m);
    }
  }
  return ok;
}

std::shared_ptr<const Translated> Find(uint64_t hash) {
  std::lock_guard lock(g_mutex);
  if (const auto it = g_done.find(hash); it != g_done.end()) return it->second;
  const auto it = g_preloaded.find(hash);
  return it == g_preloaded.end() ? nullptr : it->second;
}

std::shared_ptr<const Translated> FindObject(uint32_t object, uint32_t wait_ms) {
  std::unique_lock lock(g_mutex);
  const auto it = g_objects.find(object);
  if (it == g_objects.end()) return nullptr;
  const uint64_t hash = it->second;
  if (const auto d = g_done.find(hash); d != g_done.end()) return d->second;
  // Lo pide un draw: pasa delante de la cola (la primera vez hay miles por traducir).
  for (auto job = g_jobs.begin(); job != g_jobs.end(); ++job)
    if (job->hash == hash) {
      Job first = std::move(*job);
      g_jobs.erase(job);
      g_jobs.push_front(std::move(first));
      break;
    }
  if (wait_ms)
    g_idle_cv.wait_for(lock, std::chrono::milliseconds(wait_ms), [&] { return g_stop || g_done.count(hash) != 0; });
  const auto d = g_done.find(hash);
  return d == g_done.end() ? nullptr : d->second;
}

void WaitIdle() {
  std::unique_lock lock(g_mutex);
  g_idle_cv.wait(lock, [] { return g_stop || (g_jobs.empty() && g_busy == 0); });
}

uint64_t Progress(bool& idle) {
  std::lock_guard lock(g_mutex);
  idle = g_jobs.empty() && g_busy == 0;
  return g_done.size();
}

bool CompileHlsl(const std::string& hlsl, bool pixel, std::vector<uint32_t>& out, std::string& errors) {
  // Los pases propios también en disco: compilarlos a mitad de una transición costaba hasta 1,3 s.
  const auto dir = CacheDir();
  const auto file = dir.empty() ? dir : dir / fmt::format("u{:016X}-{}.spv", XXH3_64bits_withSeed(hlsl.data(), hlsl.size(), pixel), kTranslatorVersion);
  if (FILE* f = file.empty() ? nullptr : _wfopen(file.c_str(), L"rb")) {
    std::fseek(f, 0, SEEK_END);
    const long size = std::ftell(f);
    std::rewind(f);
    out.resize(size > 0 ? size_t(size) / 4 : 0);
    const bool ok = out.size() > 5 && std::fread(out.data(), 4, out.size(), f) == out.size() && out[0] == 0x07230203;
    std::fclose(f);
    if (ok) return true;
    out.clear();
  }
  if (!LoadDxc()) {
    errors = "dxcompiler.dll no encontrado";
    return false;
  }
  IDxcCompiler3* dxc = nullptr;
  g_dxc_create(CLSID_DxcCompiler, IID_PPV_ARGS(&dxc));
  if (!dxc) return false;
  const bool ok = CompileSpirv(dxc, hlsl, pixel, out, errors);
  dxc->Release();
  if (ok && !file.empty()) {
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    auto temp = file;
    temp += fmt::format(".{}", GetCurrentThreadId());
    if (FILE* f = _wfopen(temp.c_str(), L"wb")) {
      const bool written = std::fwrite(out.data(), 4, out.size(), f) == out.size();
      std::fclose(f);
      if (written) std::filesystem::rename(temp, file, ec);
      else std::filesystem::remove(temp, ec);
    }
  }
  return ok;
}

std::string Summary() {
  size_t pending;
  {
    std::lock_guard lock(g_mutex);
    pending = g_jobs.size() + g_busy;
  }
  const uint64_t translated = g_translated.load(), failed = g_failed.load();
  return fmt::format(
      "{} objetos creados, {} repetidos, {} no válidos; {} traducidos ({:.1f} ms de media), {} de "
      "la caché en disco, {} fallidos, {} pendientes",
      g_submitted.load(), g_duplicates.load(), g_invalid.load(), translated,
      (translated + failed) ? double(g_translate_us.load()) / 1000.0 / double(translated + failed)
                            : 0.0,
      g_disk_hits.load(), failed, pending);
}

}  // namespace ac6::vk::shaders
