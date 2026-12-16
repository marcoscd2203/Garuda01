// AC6Recomp - videos del disco remasterizados (ver ac6_movie_hd.h).
#include "ac6_movie_hd.h"

#include <initguid.h>
#include <windows.h>
#include <codecapi.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/ui/ac6_frame_tap.h>

REXCVAR_DEFINE_BOOL(ac6_movie_hd, true, "AC6",
                    "Videos del disco remasterizados (remaster/videos/<posición>.mp4) en lugar de los originales");
REXCVAR_DEFINE_STRING(ac6_movie_dump, "", "AC6/Testing",
                      "Carpeta: guarda cada cuadro de los videos del disco (lo usa el compilador para remasterizarlos)");
REXCVAR_DEFINE_STRING(ac6_movie_encode, "", "AC6/Testing",
                      "'carpeta|salida.mp4': codifica los cuadros 00001.png... de la carpeta en H.264 y termina");
REXCVAR_DECLARE(bool, ac6_remaster);
REXCVAR_DECLARE(std::string, ac6_remaster_dir);

namespace ac6::movie_hd {
namespace {

namespace fs = std::filesystem;
namespace tap = rex::ui::ac6_tap;
using Microsoft::WRL::ComPtr;
using Clock = std::chrono::steady_clock;

// Cadencia de los videos del disco (29,97).
constexpr uint32_t kRateNum = 30000, kRateDen = 1001;

struct MediaFoundation {
  bool tried = false, ok = false;
  decltype(&::MFStartup) Startup = nullptr;
  decltype(&::MFCreateMediaType) CreateMediaType = nullptr;
  decltype(&::MFCreateMemoryBuffer) CreateMemoryBuffer = nullptr;
  decltype(&::MFCreateSample) CreateSample = nullptr;
  decltype(&::MFCreateAttributes) CreateAttributes = nullptr;
  decltype(&::MFCreateSinkWriterFromURL) CreateSinkWriterFromURL = nullptr;
  decltype(&::MFCreateSourceReaderFromURL) CreateSourceReaderFromURL = nullptr;

  bool Load() {
    static std::mutex m;
    std::lock_guard lock(m);
    if (tried) return ok;
    tried = true;
    const HMODULE plat = LoadLibraryW(L"mfplat.dll");
    const HMODULE rw = LoadLibraryW(L"mfreadwrite.dll");
    if (!plat || !rw) return false;
    auto get = [](HMODULE mod, const char* name, auto& fn) {
      fn = reinterpret_cast<std::remove_reference_t<decltype(fn)>>(GetProcAddress(mod, name));
      return fn != nullptr;
    };
    ok = get(plat, "MFStartup", Startup) && get(plat, "MFCreateMediaType", CreateMediaType) &&
         get(plat, "MFCreateMemoryBuffer", CreateMemoryBuffer) && get(plat, "MFCreateSample", CreateSample) &&
         get(plat, "MFCreateAttributes", CreateAttributes) &&
         get(rw, "MFCreateSinkWriterFromURL", CreateSinkWriterFromURL) &&
         get(rw, "MFCreateSourceReaderFromURL", CreateSourceReaderFromURL);
    if (ok) ok = SUCCEEDED(Startup(MF_VERSION, MFSTARTUP_LITE));
    return ok;
  }
} mf;

fs::path RemasterRoot() {
  fs::path root = fs::u8path(REXCVAR_GET(ac6_remaster_dir));
  if (root.is_relative()) {
    wchar_t buffer[MAX_PATH * 2] = {};
    const DWORD len = GetModuleFileNameW(nullptr, buffer, DWORD(std::size(buffer)));
    if (len > 0 && len < std::size(buffer)) root = fs::path(buffer).parent_path() / root;
  }
  return root;
}

std::string Hex8(uint32_t v) {
  char b[16];
  std::snprintf(b, sizeof(b), "%08X", v);
  return b;
}

// ------------------------------------------------------------------------------------------------------ volcado

std::jthread g_dump;

bool SaveJpeg(IWICImagingFactory* wic, const fs::path& path, const uint8_t* bgr, uint32_t w, uint32_t h) {
  ComPtr<IWICStream> stream;
  ComPtr<IWICBitmapEncoder> enc;
  ComPtr<IWICBitmapFrameEncode> frame;
  ComPtr<IPropertyBag2> props;
  HRESULT hr = wic->CreateStream(&stream);
  if (SUCCEEDED(hr)) hr = stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE);
  if (SUCCEEDED(hr)) hr = wic->CreateEncoder(GUID_ContainerFormatJpeg, nullptr, &enc);
  if (SUCCEEDED(hr)) hr = enc->Initialize(stream.Get(), WICBitmapEncoderNoCache);
  if (SUCCEEDED(hr)) hr = enc->CreateNewFrame(&frame, &props);
  if (SUCCEEDED(hr)) {
    // Calidad alta y color sin submuestrear: el cuadro todavía pasa por Real-ESRGAN.
    PROPBAG2 opt[2] = {};
    opt[0].pstrName = const_cast<LPOLESTR>(L"ImageQuality");
    opt[1].pstrName = const_cast<LPOLESTR>(L"JpegYCrCbSubsampling");
    VARIANT v[2];
    VariantInit(&v[0]);
    VariantInit(&v[1]);
    v[0].vt = VT_R4;
    v[0].fltVal = 0.97f;
    v[1].vt = VT_UI1;
    v[1].bVal = WICJpegYCrCbSubsampling444;
    props->Write(2, opt, v);
    hr = frame->Initialize(props.Get());
  }
  if (SUCCEEDED(hr)) hr = frame->SetSize(w, h);
  WICPixelFormatGUID format = GUID_WICPixelFormat24bppBGR;
  if (SUCCEEDED(hr)) hr = frame->SetPixelFormat(&format);
  if (SUCCEEDED(hr)) hr = frame->WritePixels(h, w * 3, w * 3 * h, const_cast<BYTE*>(bgr));
  if (SUCCEEDED(hr)) hr = frame->Commit();
  if (SUCCEEDED(hr)) hr = enc->Commit();
  return SUCCEEDED(hr);
}

void DumpLoop(std::stop_token stop, fs::path root) {
  const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  ComPtr<IWICImagingFactory> wic;
  if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic)))) {
    REXLOG_ERROR("AC6 video HD: sin WIC, no se vuelca nada");
    return;
  }
  tap::Reset();
  tap::enabled.store(true, std::memory_order_release);
  REXLOG_WARN("AC6 video HD: volcado de los videos del disco en {}", root.string());
  uint64_t frames = 0;
  // Se guarda la última imagen vista con cada número de cuadro: al cambiar el número, la anterior ya es definitiva.
  uint32_t movie = 0, shown = 0, saved = 0;
  bool active = false, pending = false;
  uint32_t pw = 0, ph = 0;
  std::vector<uint8_t> bgr;
  fs::path dir;
  Clock::time_point last_seen{};
  auto flush = [&] {
    if (!pending) return;
    pending = false;
    char name[16];
    std::snprintf(name, sizeof(name), "%05u.jpg", shown);
    if (SaveJpeg(wic.Get(), dir / name, bgr.data(), pw, ph)) ++saved;
  };
  auto finish = [&] {
    if (!active) return;
    flush();
    std::ofstream(dir / "fin.txt") << shown << "\n";
    REXLOG_WARN("AC6 video HD: volcado del video {} terminado: {} cuadros ({} guardados)", Hex8(movie), shown, saved);
    active = false;
  };
  while (!stop.stop_requested()) {
    tap::Frame f;
    if (!tap::Next(f, 200)) {
      if (active && Clock::now() - last_seen > std::chrono::seconds(2)) finish();
      continue;
    }
    const uint64_t tag = f.movie_tag;
    if (++frames == 1 || frames % 600 == 0)
      REXLOG_WARN("AC6 video HD: cuadro {} del presentador ({}x{}, video {:X})", frames, f.width, f.height, tag);
    if (tag) {
      const uint32_t off = uint32_t(tag >> 32), n = uint32_t(tag);
      if (!active || off != movie || n + 30 < shown) {
        finish();
        movie = off;
        shown = saved = 0;
        dir = root / Hex8(movie);
        std::error_code ec;
        fs::create_directories(dir, ec);
        active = true;
        REXLOG_WARN("AC6 video HD: volcando el video {} ({}x{})", Hex8(movie), f.width, f.height);
      }
      if (n != shown) flush();
      if (n >= shown) {
        shown = n;
        pw = f.width;
        ph = f.height;
        bgr.resize(size_t(pw) * ph * 3);
        for (uint32_t y = 0; y < ph; ++y) {
          const uint8_t* row = f.pixels + size_t(y) * f.pitch;
          uint8_t* d = bgr.data() + size_t(y) * pw * 3;
          for (uint32_t x = 0; x < pw; ++x) {
            const uint32_t p = tap::Pixel10(f, row, x);
            d[3 * x + 0] = uint8_t(((p >> 20) & 1023) >> 2);
            d[3 * x + 1] = uint8_t(((p >> 10) & 1023) >> 2);
            d[3 * x + 2] = uint8_t((p & 1023) >> 2);
          }
        }
        pending = true;
      }
      last_seen = Clock::now();
    } else if (active && Clock::now() - last_seen > std::chrono::seconds(2)) {
      finish();
    }
    tap::Release(f.slot);
  }
  finish();
  tap::enabled.store(false, std::memory_order_release);
  if (SUCCEEDED(co)) CoUninitialize();
}

// ------------------------------------------------------------------------------------------------- codificación

bool LoadImageBgra(IWICImagingFactory* wic, const fs::path& path, std::vector<uint8_t>& out, uint32_t& w,
                   uint32_t& h) {
  ComPtr<IWICBitmapDecoder> dec;
  ComPtr<IWICBitmapFrameDecode> frame;
  ComPtr<IWICFormatConverter> conv;
  HRESULT hr = wic->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand,
                                              &dec);
  if (SUCCEEDED(hr)) hr = dec->GetFrame(0, &frame);
  if (SUCCEEDED(hr)) hr = frame->GetSize(&w, &h);
  if (SUCCEEDED(hr)) hr = wic->CreateFormatConverter(&conv);
  if (SUCCEEDED(hr))
    hr = conv->Initialize(frame.Get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0,
                          WICBitmapPaletteTypeCustom);
  if (SUCCEEDED(hr)) {
    out.resize(size_t(w) * h * 4);
    hr = conv->CopyPixels(nullptr, w * 4, UINT(out.size()), out.data());
  }
  return SUCCEEDED(hr);
}

// BGRA de 8 bits a NV12 BT.709 de rango limitado (color promediado 2x2).
void ToNv12(const uint8_t* bgra, uint32_t w, uint32_t h, uint8_t* dst) {
  uint8_t* uv = dst + size_t(w) * h;
  for (uint32_t y = 0; y < h; ++y) {
    const uint8_t* s = bgra + size_t(y) * w * 4;
    uint8_t* d = dst + size_t(y) * w;
    for (uint32_t x = 0; x < w; ++x)
      d[x] = uint8_t(16 + ((47 * s[4 * x + 2] + 157 * s[4 * x + 1] + 16 * s[4 * x] + 128) >> 8));
  }
  for (uint32_t y = 0; y + 1 < h; y += 2) {
    const uint8_t* a = bgra + size_t(y) * w * 4;
    const uint8_t* b = a + size_t(w) * 4;
    uint8_t* d = uv + size_t(y / 2) * w;
    for (uint32_t x = 0; x + 1 < w; x += 2) {
      const int r = a[4 * x + 2] + a[4 * x + 6] + b[4 * x + 2] + b[4 * x + 6];
      const int g = a[4 * x + 1] + a[4 * x + 5] + b[4 * x + 1] + b[4 * x + 5];
      const int bl = a[4 * x] + a[4 * x + 4] + b[4 * x] + b[4 * x + 4];
      d[x] = uint8_t(std::clamp(128 + ((-26 * r - 86 * g + 112 * bl + 512) >> 10), 0, 255));
      d[x + 1] = uint8_t(std::clamp(128 + ((112 * r - 102 * g - 10 * bl + 512) >> 10), 0, 255));
    }
  }
}

HRESULT OpenEncoder(const fs::path& out, uint32_t w, uint32_t h, ComPtr<IMFSinkWriter>& sink, DWORD& stream) {
  ComPtr<IMFAttributes> attr;
  HRESULT hr = mf.CreateAttributes(&attr, 2);
  if (SUCCEEDED(hr)) hr = attr->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE);
  if (SUCCEEDED(hr)) hr = attr->SetGUID(MF_TRANSCODE_CONTAINERTYPE, MFTranscodeContainerType_MPEG4);
  if (SUCCEEDED(hr)) hr = mf.CreateSinkWriterFromURL(out.c_str(), nullptr, attr.Get(), &sink);
  ComPtr<IMFMediaType> t, in;
  if (SUCCEEDED(hr)) hr = mf.CreateMediaType(&t);
  // ~4,7 bits por píxel y segundo a 29,97: 17 Mb/s a 2560x1440.
  const UINT32 bitrate = UINT32(std::clamp(double(w) * h * 4.7, 4e6, 60e6));
  if (SUCCEEDED(hr)) hr = t->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
  if (SUCCEEDED(hr)) hr = t->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264);
  if (SUCCEEDED(hr)) hr = t->SetUINT32(MF_MT_AVG_BITRATE, bitrate);
  if (SUCCEEDED(hr)) hr = t->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
  if (SUCCEEDED(hr)) hr = t->SetUINT32(MF_MT_MPEG2_PROFILE, eAVEncH264VProfile_High);
  if (SUCCEEDED(hr)) hr = t->SetUINT32(MF_MT_YUV_MATRIX, MFVideoTransferMatrix_BT709);
  if (SUCCEEDED(hr)) hr = t->SetUINT32(MF_MT_VIDEO_NOMINAL_RANGE, MFNominalRange_16_235);
  if (SUCCEEDED(hr)) hr = MFSetAttributeSize(t.Get(), MF_MT_FRAME_SIZE, w, h);
  if (SUCCEEDED(hr)) hr = MFSetAttributeRatio(t.Get(), MF_MT_FRAME_RATE, kRateNum, kRateDen);
  if (SUCCEEDED(hr)) hr = MFSetAttributeRatio(t.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
  if (SUCCEEDED(hr)) hr = sink->AddStream(t.Get(), &stream);
  if (SUCCEEDED(hr)) hr = mf.CreateMediaType(&in);
  if (SUCCEEDED(hr)) hr = in->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
  if (SUCCEEDED(hr)) hr = in->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12);
  if (SUCCEEDED(hr)) hr = in->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
  if (SUCCEEDED(hr)) hr = in->SetUINT32(MF_MT_YUV_MATRIX, MFVideoTransferMatrix_BT709);
  if (SUCCEEDED(hr)) hr = in->SetUINT32(MF_MT_VIDEO_NOMINAL_RANGE, MFNominalRange_16_235);
  if (SUCCEEDED(hr)) hr = MFSetAttributeSize(in.Get(), MF_MT_FRAME_SIZE, w, h);
  if (SUCCEEDED(hr)) hr = MFSetAttributeRatio(in.Get(), MF_MT_FRAME_RATE, kRateNum, kRateDen);
  if (SUCCEEDED(hr)) hr = MFSetAttributeRatio(in.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
  if (SUCCEEDED(hr)) hr = sink->SetInputMediaType(stream, in.Get(), nullptr);
  if (SUCCEEDED(hr)) hr = sink->BeginWriting();
  return hr;
}

// Cuadros 00001.png, 00002.png... de la carpeta, en orden. Los va borrando: el compilador los deja ahí a medida que
// Real-ESRGAN termina cada tanda, y escribe fin.txt cuando ya no hay más.
int Encode(const fs::path& dir, const fs::path& out) {
  const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  ComPtr<IWICImagingFactory> wic;
  if (!mf.Load() ||
      FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic)))) {
    REXLOG_ERROR("AC6 video HD: sin Media Foundation o WIC");
    return 2;
  }
  ComPtr<IMFSinkWriter> sink;
  DWORD stream = 0;
  uint32_t w = 0, h = 0, n = 1;
  std::vector<uint8_t> bgra, nv12;
  const fs::path part = fs::path(out).concat(L".parcial");
  auto last = Clock::now();
  for (;;) {
    wchar_t name[16];
    std::swprintf(name, 16, L"%05u.png", n);
    const fs::path p = dir / name;
    std::error_code ec;
    if (!fs::exists(p, ec)) {
      if (fs::exists(dir / "fin.txt", ec) && !fs::exists(p, ec)) break;
      if (Clock::now() - last > std::chrono::minutes(20)) {
        REXLOG_ERROR("AC6 video HD: sin cuadro {} tras 20 minutos", n);
        return 3;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(100));
      continue;
    }
    uint32_t fw = 0, fh = 0;
    if (!LoadImageBgra(wic.Get(), p, bgra, fw, fh)) {
      // Puede estar a medio mover: se reintenta.
      std::this_thread::sleep_for(std::chrono::milliseconds(200));
      if (!LoadImageBgra(wic.Get(), p, bgra, fw, fh)) {
        REXLOG_ERROR("AC6 video HD: no se puede leer {}", p.string());
        return 4;
      }
    }
    if (!sink) {
      w = fw & ~1u;
      h = fh & ~1u;
      fs::remove(part, ec);
      const HRESULT hr = OpenEncoder(part, w, h, sink, stream);
      if (FAILED(hr)) {
        REXLOG_ERROR("AC6 video HD: el codificador H.264 no arranca (0x{:08X})", uint32_t(hr));
        return 5;
      }
    }
    if (fw < w || fh < h) {
      REXLOG_ERROR("AC6 video HD: el cuadro {} mide {}x{} (se esperaba {}x{})", n, fw, fh, w, h);
      return 6;
    }
    nv12.resize(size_t(w) * h * 3 / 2);
    if (fw != w) {  // ancho impar: se recorta una columna
      for (uint32_t y = 0; y < h; ++y) std::memmove(bgra.data() + size_t(y) * w * 4, bgra.data() + size_t(y) * fw * 4, size_t(w) * 4);
    }
    ToNv12(bgra.data(), w, h, nv12.data());
    ComPtr<IMFMediaBuffer> buffer;
    ComPtr<IMFSample> sample;
    HRESULT hr = mf.CreateMemoryBuffer(DWORD(nv12.size()), &buffer);
    BYTE* mem = nullptr;
    if (SUCCEEDED(hr)) hr = buffer->Lock(&mem, nullptr, nullptr);
    if (SUCCEEDED(hr)) {
      std::memcpy(mem, nv12.data(), nv12.size());
      buffer->Unlock();
      hr = buffer->SetCurrentLength(DWORD(nv12.size()));
    }
    if (SUCCEEDED(hr)) hr = mf.CreateSample(&sample);
    if (SUCCEEDED(hr)) hr = sample->AddBuffer(buffer.Get());
    const LONGLONG t0 = LONGLONG((n - 1) * 10000000ull * kRateDen / kRateNum);
    const LONGLONG t1 = LONGLONG(n * 10000000ull * kRateDen / kRateNum);
    if (SUCCEEDED(hr)) hr = sample->SetSampleTime(t0);
    if (SUCCEEDED(hr)) hr = sample->SetSampleDuration(t1 - t0);
    if (SUCCEEDED(hr)) hr = sink->WriteSample(stream, sample.Get());
    if (FAILED(hr)) {
      REXLOG_ERROR("AC6 video HD: falló el cuadro {} (0x{:08X})", n, uint32_t(hr));
      return 7;
    }
    fs::remove(p, ec);
    if (n % 300 == 0) REXLOG_WARN("AC6 video HD: {} cuadros codificados", n);
    ++n;
    last = Clock::now();
  }
  if (!sink) {
    REXLOG_ERROR("AC6 video HD: no hay cuadros en {}", dir.string());
    return 8;
  }
  if (FAILED(sink->Finalize())) return 9;
  sink.Reset();
  std::error_code ec;
  fs::remove(out, ec);
  fs::rename(part, out, ec);
  if (ec) return 10;
  REXLOG_WARN("AC6 video HD: {} cuadros de {}x{} en {}", n - 1, w, h, out.string());
  if (SUCCEEDED(co)) CoUninitialize();
  return 0;
}

// ------------------------------------------------------------------------------------------------- reproducción

struct Decoded {
  uint32_t index = 0;
  std::vector<uint8_t> rgba;
};

constexpr size_t kAhead = 6;  // cuadros decodificados por delante

struct Player {
  std::mutex mutex;
  std::condition_variable cv;
  std::jthread thread;
  uint32_t movie = 0;  // posición del video que se decodifica (válido con thread)
  bool running = false;
  uint32_t want = 0;
  Clock::time_point asked{};
  uint32_t width = 0, height = 0;
  std::deque<Decoded> ring;
  std::map<uint32_t, bool> exists;  // posición -> hay MP4
} g_player;

void DecodeLoop(std::stop_token stop, fs::path path) {
  Player& p = g_player;
  const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  ComPtr<IMFSourceReader> reader;
  ComPtr<IMFAttributes> attr;
  HRESULT hr = mf.Load() ? mf.CreateAttributes(&attr, 1) : E_FAIL;
  if (SUCCEEDED(hr)) hr = attr->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);
  if (SUCCEEDED(hr)) hr = mf.CreateSourceReaderFromURL(path.c_str(), attr.Get(), &reader);
  ComPtr<IMFMediaType> type;
  if (SUCCEEDED(hr)) hr = reader->SetStreamSelection(DWORD(MF_SOURCE_READER_ALL_STREAMS), FALSE);
  if (SUCCEEDED(hr)) hr = reader->SetStreamSelection(DWORD(MF_SOURCE_READER_FIRST_VIDEO_STREAM), TRUE);
  if (SUCCEEDED(hr)) hr = mf.CreateMediaType(&type);
  if (SUCCEEDED(hr)) hr = type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
  if (SUCCEEDED(hr)) hr = type->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
  if (SUCCEEDED(hr)) hr = reader->SetCurrentMediaType(DWORD(MF_SOURCE_READER_FIRST_VIDEO_STREAM), nullptr, type.Get());
  UINT32 w = 0, h = 0;
  LONG default_stride = 0;
  if (SUCCEEDED(hr)) {
    ComPtr<IMFMediaType> current;
    hr = reader->GetCurrentMediaType(DWORD(MF_SOURCE_READER_FIRST_VIDEO_STREAM), &current);
    if (SUCCEEDED(hr)) hr = MFGetAttributeSize(current.Get(), MF_MT_FRAME_SIZE, &w, &h);
    if (SUCCEEDED(hr)) default_stride = LONG(MFGetAttributeUINT32(current.Get(), MF_MT_DEFAULT_STRIDE, UINT32(w * 4)));
  }
  if (FAILED(hr) || !w || !h) {
    REXLOG_ERROR("AC6 video HD: no se puede abrir {} (0x{:08X})", path.string(), uint32_t(hr));
    std::lock_guard lock(p.mutex);
    p.exists[p.movie] = false;
    p.running = false;
    if (SUCCEEDED(co)) CoUninitialize();
    return;
  }
  REXLOG_WARN("AC6 video HD: reproduciendo {} ({}x{})", path.filename().string(), w, h);
  {
    std::lock_guard lock(p.mutex);
    p.width = w;
    p.height = h;
  }
  uint32_t next = 1;  // número del siguiente cuadro que saldrá del lector
  bool ended = false;
  while (!stop.stop_requested()) {
    uint32_t want = 0;
    {
      std::unique_lock lock(p.mutex);
      // Con el anillo lleno, despierta cada 20 ms (o al pedir otro cuadro) para soltar lo ya mostrado o saltar.
      p.cv.wait_for(lock, std::chrono::milliseconds(20),
                    [&] { return stop.stop_requested() || (p.ring.size() < kAhead && !ended); });
      // Sin peticiones durante un rato: el video terminó o se cortó.
      if (Clock::now() - p.asked > std::chrono::seconds(3)) break;
      want = p.want;
      while (!p.ring.empty() && p.ring.front().index + 2 < want) p.ring.pop_front();
      const bool behind = !p.ring.empty() ? want + 2 < p.ring.front().index : want + 2 < next;
      const bool jump = want > next + 45;
      if (want && (behind || jump)) {
        p.ring.clear();
        PROPVARIANT pos;
        PropVariantInit(&pos);
        pos.vt = VT_I8;
        pos.hVal.QuadPart = LONGLONG((want - 1) * 10000000ull * kRateDen / kRateNum);
        reader->SetCurrentPosition(GUID{}, pos);  // GUID_NULL: 100 ns
        PropVariantClear(&pos);
        next = want;
        ended = false;
      }
      if (p.ring.size() >= kAhead || ended) continue;
    }
    DWORD flags = 0;
    LONGLONG ts = 0;
    ComPtr<IMFSample> sample;
    hr = reader->ReadSample(DWORD(MF_SOURCE_READER_FIRST_VIDEO_STREAM), 0, nullptr, &flags, &ts, &sample);
    if (FAILED(hr)) break;
    if (flags & MF_SOURCE_READERF_ENDOFSTREAM) {
      ended = true;
      continue;
    }
    if (!sample) continue;
    const uint32_t index = uint32_t((uint64_t(std::max<LONGLONG>(ts, 0)) * kRateNum + 5000000ull * kRateDen) /
                                    (10000000ull * kRateDen)) + 1;
    next = index + 1;
    if (index + 2 < want) continue;  // ya pasó: se sigue decodificando hasta alcanzarlo
    ComPtr<IMFMediaBuffer> buffer;
    if (FAILED(sample->ConvertToContiguousBuffer(&buffer))) continue;
    Decoded d;
    d.index = index;
    d.rgba.resize(size_t(w) * h * 4);
    ComPtr<IMF2DBuffer> two_d;
    BYTE* scan0 = nullptr;
    LONG pitch = 0;
    bool locked2d = SUCCEEDED(buffer.As(&two_d)) && SUCCEEDED(two_d->Lock2D(&scan0, &pitch));
    BYTE* mem = nullptr;
    if (!locked2d) {
      if (FAILED(buffer->Lock(&mem, nullptr, nullptr))) continue;
      pitch = default_stride;
      scan0 = pitch < 0 ? mem + size_t(h - 1) * size_t(-pitch) : mem;
    }
    for (uint32_t y = 0; y < h; ++y) {
      const uint32_t* s = reinterpret_cast<const uint32_t*>(scan0 + ptrdiff_t(y) * pitch);
      uint32_t* o = reinterpret_cast<uint32_t*>(d.rgba.data() + size_t(y) * w * 4);
      // De BGRX (RGB32 de Media Foundation) a RGBA: la composición, las capturas y el grabador leen RGBA.
      for (uint32_t x = 0; x < w; ++x) {
        const uint32_t v = s[x];
        o[x] = 0xFF000000u | (v & 0x0000FF00u) | ((v >> 16) & 0xFFu) | ((v & 0xFFu) << 16);
      }
    }
    if (locked2d) two_d->Unlock2D();
    else buffer->Unlock();
    std::lock_guard lock(p.mutex);
    p.ring.push_back(std::move(d));
  }
  {
    std::lock_guard lock(p.mutex);
    p.ring.clear();
    p.running = false;
  }
  reader.Reset();
  if (SUCCEEDED(co)) CoUninitialize();
}

}  // namespace

void Start() {
  const std::string encode = REXCVAR_GET(ac6_movie_encode);
  if (!encode.empty()) {
    const size_t bar = encode.find('|');
    int code = 1;
    if (bar != std::string::npos)
      code = Encode(fs::u8path(encode.substr(0, bar)), fs::u8path(encode.substr(bar + 1)));
    REXLOG_WARN("AC6 video HD: codificación terminada ({})", code);
    TerminateProcess(GetCurrentProcess(), UINT(code));
  }
  const std::string dump = REXCVAR_GET(ac6_movie_dump);
  if (!dump.empty()) g_dump = std::jthread(DumpLoop, fs::u8path(dump));
}

void Shutdown() {
  if (g_dump.joinable()) {
    g_dump.request_stop();
    g_dump.join();
  }
  std::jthread t;
  {
    std::lock_guard lock(g_player.mutex);
    t = std::move(g_player.thread);
  }
  if (t.joinable()) {
    t.request_stop();
    g_player.cv.notify_all();
    t.join();
  }
}

bool Frame(uint64_t tag, const std::function<void(const uint8_t*, uint32_t, uint32_t, uint32_t)>& use) {
  if (!REXCVAR_GET(ac6_movie_hd) || !REXCVAR_GET(ac6_remaster) || !tag) return false;
  if (!REXCVAR_GET(ac6_movie_dump).empty()) return false;  // el volcado necesita los cuadros originales
  const uint32_t movie = uint32_t(tag >> 32), n = uint32_t(tag);
  Player& p = g_player;
  fs::path path;
  std::jthread old;
  {
    std::lock_guard lock(p.mutex);
    if (!p.running || p.movie != movie) {
      path = RemasterRoot() / "videos" / (Hex8(movie) + ".mp4");
      auto it = p.exists.find(movie);
      if (it == p.exists.end()) {
        std::error_code ec;
        it = p.exists.emplace(movie, fs::is_regular_file(path, ec)).first;
      }
      if (!it->second) return false;
      old = std::move(p.thread);
    }
  }
  if (!path.empty()) {
    // El hilo anterior (otro video, o uno que ya terminó) se cierra antes de empezar: al salir vacía el anillo.
    if (old.joinable()) {
      old.request_stop();
      p.cv.notify_all();
      old.join();
    }
    std::lock_guard lock(p.mutex);
    p.ring.clear();
    p.movie = movie;
    p.running = true;
    p.want = n;
    p.asked = Clock::now();
    p.thread = std::jthread(DecodeLoop, path);
  }
  std::lock_guard lock(p.mutex);
  p.want = n;
  p.asked = Clock::now();
  p.cv.notify_all();
  const Decoded* best = nullptr;
  for (const Decoded& d : p.ring)
    if (d.index <= n && n - d.index <= 2 && (!best || d.index > best->index)) best = &d;
  if (!best) return false;
  use(best->rgba.data(), p.width, p.height, p.width * 4);
  return true;
}

}  // namespace ac6::movie_hd
