// AC6Recomp - grabación de video y capturas de pantalla (ver ac6_media.h).
//
// Media Foundation viene con Windows 10/11 (las ediciones N necesitan el paquete multimedia), así
// que se carga al grabar: sin él el juego arranca igual y F8 solo avisa.

#include "ac6_media.h"

#include "ac6_menu.h"

#include <rex/audio/ac6_audio_tap.h>
#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/logging.h>
#include <rex/ui/ac6_frame_tap.h>
#include <rex/ui/keybinds.h>
#include <rex/ui/presenter.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <mutex>
#include <thread>
#include <vector>

#if defined(_WIN32)
#include <initguid.h>
#include <windows.h>
#include <codecapi.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wincodec.h>
#include <wrl/client.h>
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "mfuuid.lib")
#pragma comment(lib, "windowscodecs.lib")
#endif

REXCVAR_DEFINE_BOOL(ac6_media_keys, true, "AC6",
                    "Teclas F8 (grabar video) y F12 (captura de pantalla)");
REXCVAR_DEFINE_INT32(ac6_video_quality, 100, "AC6",
                     "Calidad del video grabado con F8, en tanto por ciento (100 = 0,12 bits por píxel)")
    .range(25, 300);
REXCVAR_DEFINE_STRING(ac6_media_dir, "", "AC6/Testing",
                      "Pruebas: carpeta donde se crean videos y capturas (vacío = la del juego)");
REXCVAR_DEFINE_STRING(ac6_media_action, "", "AC6/Testing",
                      "Pruebas: video o captura (seguido de cualquier cosa para repetir) hace lo "
                      "mismo que F8 o F12");

namespace ac6::media {
namespace {

namespace fs = std::filesystem;
namespace tap = rex::ui::ac6_tap;
using Clock = std::chrono::steady_clock;

rex::ui::Presenter* g_presenter = nullptr;
std::mutex g_toast_mutex;
std::string g_toast;
Clock::time_point g_toast_until;
std::jthread g_test_thread;

int64_t NowUs() {
  return std::chrono::duration_cast<std::chrono::microseconds>(Clock::now().time_since_epoch())
      .count();
}

void Say(const std::string& es, const std::string& en, bool error = false) {
  const std::string& text = ac6::menu::MenuInEnglish() ? en : es;
  // Nivel error: es el único que se escribe en modo rendimiento.
  if (error) REXLOG_ERROR("AC6 video y capturas: {}", es);
  else REXLOG_WARN("AC6 video y capturas: {}", es);
  std::lock_guard lock(g_toast_mutex);
  g_toast = text;
  g_toast_until = Clock::now() + std::chrono::seconds(5);
}

// Carpeta/AC6-20261125-120000.ext, sin pisar una anterior del mismo segundo.
fs::path NewFile(const char* folder, const char* ext) {
  const std::string custom = REXCVAR_GET(ac6_media_dir);
  const fs::path dir =
      (custom.empty() ? rex::filesystem::GetExecutableFolder() : fs::u8path(custom)) / folder;
  std::error_code ec;
  fs::create_directories(dir, ec);
  if (!fs::is_directory(dir, ec)) return {};
  const std::time_t now = std::time(nullptr);
  std::tm local{};
  localtime_s(&local, &now);
  char stamp[32];
  std::strftime(stamp, sizeof(stamp), "%Y%m%d-%H%M%S", &local);
  for (int i = 1; i < 100; ++i) {
    std::string name = std::string("AC6-") + stamp;
    if (i > 1) name += "-" + std::to_string(i);
    const fs::path path = dir / (name + ext);
    if (!fs::exists(path, ec)) return path;
  }
  return {};
}

#if defined(_WIN32)
using Microsoft::WRL::ComPtr;

// ------------------------------------------------------------------ capturas

bool WritePng(const fs::path& path, const rex::ui::RawImage& img) {
  ComPtr<IWICImagingFactory> factory;
  if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                              IID_PPV_ARGS(&factory)))) {
    return false;
  }
  std::vector<uint8_t> bgr(size_t(img.width) * img.height * 3);
  for (uint32_t y = 0; y < img.height; ++y) {
    const uint8_t* s = img.data.data() + size_t(y) * img.stride;
    uint8_t* d = bgr.data() + size_t(y) * img.width * 3;
    for (uint32_t x = 0; x < img.width; ++x, s += 4, d += 3) {
      d[0] = s[2];
      d[1] = s[1];
      d[2] = s[0];
    }
  }
  ComPtr<IWICStream> stream;
  ComPtr<IWICBitmapEncoder> encoder;
  ComPtr<IWICBitmapFrameEncode> frame;
  WICPixelFormatGUID format = GUID_WICPixelFormat24bppBGR;
  return SUCCEEDED(factory->CreateStream(&stream)) &&
         SUCCEEDED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE)) &&
         SUCCEEDED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) &&
         SUCCEEDED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)) &&
         SUCCEEDED(encoder->CreateNewFrame(&frame, nullptr)) &&
         SUCCEEDED(frame->Initialize(nullptr)) &&
         SUCCEEDED(frame->SetSize(img.width, img.height)) &&
         SUCCEEDED(frame->SetPixelFormat(&format)) &&
         SUCCEEDED(frame->WritePixels(img.height, img.width * 3, UINT(bgr.size()), bgr.data())) &&
         SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit());
}

std::mutex g_shot_mutex;
std::jthread g_shot_thread;
std::atomic<bool> g_shot_busy{false};

void Screenshot() {
  if (!g_presenter || g_shot_busy.exchange(true)) return;
  std::lock_guard lock(g_shot_mutex);
  g_shot_thread = std::jthread([] {
    rex::ui::RawImage img;
    if (!g_presenter->CaptureGuestOutput(img)) {
      Say("Todavía no hay imagen que capturar", "There is no image to capture yet", true);
    } else {
      const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
      const fs::path path = NewFile("capturas", ".png");
      if (!path.empty() && WritePng(path, img)) {
        const std::string name = "capturas/" + path.filename().string();
        Say("Captura guardada: " + name, "Screenshot saved: " + name);
      } else {
        Say("No se pudo guardar la captura", "The screenshot could not be saved", true);
      }
      if (SUCCEEDED(co)) CoUninitialize();
    }
    g_shot_busy.store(false);
  });
}

// --------------------------------------------------------------------- video

struct MediaFoundation {
  bool tried = false, ok = false;
  decltype(&::MFStartup) Startup = nullptr;
  decltype(&::MFShutdown) Shutdown = nullptr;
  decltype(&::MFCreateMediaType) CreateMediaType = nullptr;
  decltype(&::MFCreateMemoryBuffer) CreateMemoryBuffer = nullptr;
  decltype(&::MFCreateSample) CreateSample = nullptr;
  decltype(&::MFCreateAttributes) CreateAttributes = nullptr;
  decltype(&::MFCreateSinkWriterFromURL) CreateSinkWriterFromURL = nullptr;

  bool Load() {
    if (tried) return ok;
    tried = true;
    const HMODULE plat = LoadLibraryW(L"mfplat.dll");
    const HMODULE rw = LoadLibraryW(L"mfreadwrite.dll");
    if (!plat || !rw) return false;
    auto get = [](HMODULE m, const char* name, auto& fn) {
      fn = reinterpret_cast<std::remove_reference_t<decltype(fn)>>(GetProcAddress(m, name));
      return fn != nullptr;
    };
    ok = get(plat, "MFStartup", Startup) && get(plat, "MFShutdown", Shutdown) &&
         get(plat, "MFCreateMediaType", CreateMediaType) &&
         get(plat, "MFCreateMemoryBuffer", CreateMemoryBuffer) &&
         get(plat, "MFCreateSample", CreateSample) &&
         get(plat, "MFCreateAttributes", CreateAttributes) &&
         get(rw, "MFCreateSinkWriterFromURL", CreateSinkWriterFromURL);
    return ok;
  }
} mf;

constexpr int kAudioRate = 48000;
constexpr uint32_t kMaxWidth = 4096, kMaxHeight = 2304;  // límite de H.264 5.1-5.2

std::mutex g_rec_mutex;  // arranque y parada
std::jthread g_encoder;
std::atomic<bool> g_recording{false};
std::atomic<int64_t> g_start_us{0};

std::mutex g_audio_mutex;
std::vector<int16_t> g_audio;

void AudioTap(const float* samples, size_t frames) {
  std::lock_guard lock(g_audio_mutex);
  if (g_audio.size() > size_t(kAudioRate) * 2 * 4) return;  // codificador atascado: 4 s
  const size_t at = g_audio.size();
  g_audio.resize(at + frames * 2);
  for (size_t i = 0; i < frames * 2; ++i)
    g_audio[at + i] = int16_t(std::clamp(samples[i], -1.0f, 1.0f) * 32767.0f);
}

// De R10G10B10A2 a NV12 BT.709 de rango limitado (color promediado 2x2). Si el cuadro no mide lo
// mismo que el video (las películas del juego son 720p) se ajusta por vecino más cercano.
struct Converter {
  uint32_t w = 0, h = 0;
  std::vector<uint32_t> columns, row0, row1;

  const uint32_t* Row(const tap::Frame& f, uint32_t y, std::vector<uint32_t>& scratch) {
    if (f.width == w && f.height == h)
      return reinterpret_cast<const uint32_t*>(f.pixels + size_t(y) * f.pitch);
    const auto* src = reinterpret_cast<const uint32_t*>(
        f.pixels + size_t(uint64_t(y) * f.height / h) * f.pitch);
    scratch.resize(w);
    for (uint32_t x = 0; x < w; ++x) scratch[x] = src[uint64_t(x) * f.width / w];
    return scratch.data();
  }

  static void Luma(const uint32_t* s, uint8_t* d, uint32_t n) {
    for (uint32_t x = 0; x < n; ++x) {
      const uint32_t p = s[x];
      d[x] = uint8_t(
          16 + ((47 * (p & 1023) + 157 * ((p >> 10) & 1023) + 16 * ((p >> 20) & 1023) + 512) >> 10));
    }
  }

  static void Chroma(const uint32_t* a, const uint32_t* b, uint8_t* d, uint32_t n) {
    for (uint32_t x = 0; x < n; ++x) {
      const uint32_t p0 = a[2 * x], p1 = a[2 * x + 1], p2 = b[2 * x], p3 = b[2 * x + 1];
      const int r = int((p0 & 1023) + (p1 & 1023) + (p2 & 1023) + (p3 & 1023));
      const int g = int(((p0 >> 10) & 1023) + ((p1 >> 10) & 1023) + ((p2 >> 10) & 1023) +
                        ((p3 >> 10) & 1023));
      const int bl = int(((p0 >> 20) & 1023) + ((p1 >> 20) & 1023) + ((p2 >> 20) & 1023) +
                         ((p3 >> 20) & 1023));
      d[2 * x] = uint8_t(128 + ((-26 * r - 86 * g + 112 * bl + 2048) >> 12));
      d[2 * x + 1] = uint8_t(128 + ((112 * r - 102 * g - 10 * bl + 2048) >> 12));
    }
  }

  void Run(const tap::Frame& f, uint8_t* dst) {
    uint8_t* uv = dst + size_t(w) * h;
    for (uint32_t y = 0; y < h; y += 2) {
      const uint32_t* a = Row(f, y, row0);
      const uint32_t* b = Row(f, y + 1, row1);
      Luma(a, dst + size_t(y) * w, w);
      Luma(b, dst + size_t(y + 1) * w, w);
      Chroma(a, b, uv + size_t(y / 2) * w, w / 2);
    }
  }
};

struct Writer {
  ComPtr<IMFSinkWriter> sink;
  DWORD video = 0, audio = 0;
  uint32_t w = 0, h = 0;
};

HRESULT AddStreams(Writer& wr) {
  ComPtr<IMFMediaType> out, in;
  HRESULT hr = mf.CreateMediaType(&out);
  const double bits = double(wr.w) * wr.h * 60.0 * 0.12 * REXCVAR_GET(ac6_video_quality) / 100.0;
  const UINT32 bitrate = UINT32(std::clamp(bits, 4e6, 240e6));
  if (SUCCEEDED(hr)) hr = out->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
  if (SUCCEEDED(hr)) hr = out->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264);
  if (SUCCEEDED(hr)) hr = out->SetUINT32(MF_MT_AVG_BITRATE, bitrate);
  if (SUCCEEDED(hr)) hr = out->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
  if (SUCCEEDED(hr)) hr = out->SetUINT32(MF_MT_MPEG2_PROFILE, eAVEncH264VProfile_High);
  if (SUCCEEDED(hr)) hr = out->SetUINT32(MF_MT_YUV_MATRIX, MFVideoTransferMatrix_BT709);
  if (SUCCEEDED(hr)) hr = out->SetUINT32(MF_MT_VIDEO_NOMINAL_RANGE, MFNominalRange_16_235);
  if (SUCCEEDED(hr)) hr = MFSetAttributeSize(out.Get(), MF_MT_FRAME_SIZE, wr.w, wr.h);
  if (SUCCEEDED(hr)) hr = MFSetAttributeRatio(out.Get(), MF_MT_FRAME_RATE, 60, 1);
  if (SUCCEEDED(hr)) hr = MFSetAttributeRatio(out.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
  if (SUCCEEDED(hr)) hr = wr.sink->AddStream(out.Get(), &wr.video);
  if (SUCCEEDED(hr)) hr = mf.CreateMediaType(&in);
  if (SUCCEEDED(hr)) hr = in->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
  if (SUCCEEDED(hr)) hr = in->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12);
  if (SUCCEEDED(hr)) hr = in->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
  if (SUCCEEDED(hr)) hr = in->SetUINT32(MF_MT_YUV_MATRIX, MFVideoTransferMatrix_BT709);
  if (SUCCEEDED(hr)) hr = in->SetUINT32(MF_MT_VIDEO_NOMINAL_RANGE, MFNominalRange_16_235);
  if (SUCCEEDED(hr)) hr = MFSetAttributeSize(in.Get(), MF_MT_FRAME_SIZE, wr.w, wr.h);
  if (SUCCEEDED(hr)) hr = MFSetAttributeRatio(in.Get(), MF_MT_FRAME_RATE, 60, 1);
  if (SUCCEEDED(hr)) hr = MFSetAttributeRatio(in.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
  if (SUCCEEDED(hr)) hr = wr.sink->SetInputMediaType(wr.video, in.Get(), nullptr);
  if (FAILED(hr)) return hr;

  out.Reset();
  in.Reset();
  hr = mf.CreateMediaType(&out);
  if (SUCCEEDED(hr)) hr = out->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
  if (SUCCEEDED(hr)) hr = out->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_AAC);
  if (SUCCEEDED(hr)) hr = out->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
  if (SUCCEEDED(hr)) hr = out->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, kAudioRate);
  if (SUCCEEDED(hr)) hr = out->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2);
  if (SUCCEEDED(hr)) hr = out->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 24000);
  if (SUCCEEDED(hr)) hr = wr.sink->AddStream(out.Get(), &wr.audio);
  if (SUCCEEDED(hr)) hr = mf.CreateMediaType(&in);
  if (SUCCEEDED(hr)) hr = in->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
  if (SUCCEEDED(hr)) hr = in->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
  if (SUCCEEDED(hr)) hr = in->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
  if (SUCCEEDED(hr)) hr = in->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, kAudioRate);
  if (SUCCEEDED(hr)) hr = in->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2);
  if (SUCCEEDED(hr)) hr = in->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, 4);
  if (SUCCEEDED(hr)) hr = in->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, kAudioRate * 4);
  if (SUCCEEDED(hr)) hr = wr.sink->SetInputMediaType(wr.audio, in.Get(), nullptr);
  return hr;
}

bool OpenWriter(Writer& wr, const fs::path& path, bool hardware) {
  ComPtr<IMFAttributes> attr;
  HRESULT hr = mf.CreateAttributes(&attr, 3);
  if (SUCCEEDED(hr)) hr = attr->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, hardware);
  if (SUCCEEDED(hr)) hr = attr->SetGUID(MF_TRANSCODE_CONTAINERTYPE, MFTranscodeContainerType_MPEG4);
  if (SUCCEEDED(hr)) hr = mf.CreateSinkWriterFromURL(path.c_str(), nullptr, attr.Get(), &wr.sink);
  if (SUCCEEDED(hr)) hr = AddStreams(wr);
  if (SUCCEEDED(hr)) hr = wr.sink->BeginWriting();
  if (SUCCEEDED(hr)) return true;
  REXLOG_ERROR("AC6 video: el codificador {} no arranca (0x{:08X})",
               hardware ? "por hardware" : "por software", uint32_t(hr));
  wr.sink.Reset();
  std::error_code ec;
  fs::remove(path, ec);
  return false;
}

HRESULT MakeSample(const void* data, DWORD size, ComPtr<IMFSample>& sample,
                   ComPtr<IMFMediaBuffer>& buffer) {
  HRESULT hr = mf.CreateMemoryBuffer(size, &buffer);
  if (SUCCEEDED(hr) && data) {
    BYTE* p = nullptr;
    hr = buffer->Lock(&p, nullptr, nullptr);
    if (SUCCEEDED(hr)) {
      std::memcpy(p, data, size);
      buffer->Unlock();
    }
  }
  if (SUCCEEDED(hr)) hr = buffer->SetCurrentLength(size);
  if (SUCCEEDED(hr)) hr = mf.CreateSample(&sample);
  if (SUCCEEDED(hr)) hr = sample->AddBuffer(buffer.Get());
  return hr;
}

HRESULT WriteAudio(Writer& wr, const int16_t* pcm, size_t frames, uint64_t at) {
  ComPtr<IMFSample> sample;
  ComPtr<IMFMediaBuffer> buffer;
  HRESULT hr = MakeSample(pcm, DWORD(frames * 4), sample, buffer);
  if (SUCCEEDED(hr)) hr = sample->SetSampleTime(LONGLONG(at * 10000000ull / kAudioRate));
  if (SUCCEEDED(hr)) hr = sample->SetSampleDuration(LONGLONG(frames * 10000000ull / kAudioRate));
  if (SUCCEEDED(hr)) hr = wr.sink->WriteSample(wr.audio, sample.Get());
  return hr;
}

void EncoderMain(std::stop_token stop) {
  const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  const bool started = SUCCEEDED(mf.Startup(MF_VERSION, MFSTARTUP_LITE));
  SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);

  Writer wr;
  Converter conv;
  fs::path path;
  bool failed = !started, opened = false;
  ComPtr<IMFSample> prev;
  LONGLONG prev_t = 0;
  uint64_t audio_done = 0, frames_out = 0;
  int64_t start_us = 0, last_us = 0;
  std::vector<int16_t> pcm;

  auto write_prev = [&](LONGLONG duration) {
    if (!prev) return;
    prev->SetSampleDuration(std::max<LONGLONG>(duration, 1));
    const HRESULT hr = wr.sink->WriteSample(wr.video, prev.Get());
    if (FAILED(hr)) {
      REXLOG_ERROR("AC6 video: no se pudo escribir un cuadro (0x{:08X})", uint32_t(hr));
      failed = true;
    } else {
      ++frames_out;
    }
    prev.Reset();
  };
  // Silencio hasta `target` muestras, si el sonido va más de 100 ms por detrás.
  auto pad_audio = [&](uint64_t target, uint64_t margin) {
    while (!failed && audio_done + margin < target) {
      const size_t n = size_t(std::min<uint64_t>(target - audio_done, 4800));
      const std::vector<int16_t> zero(n * 2);
      if (FAILED(WriteAudio(wr, zero.data(), n, audio_done))) failed = true;
      audio_done += n;
    }
  };

  while (!failed && !stop.stop_requested()) {
    tap::Frame f;
    const bool got = tap::Next(f, 50);
    if (got && !opened) {
      // El video nace con el primer cuadro y con su tamaño.
      double k = std::min({1.0, double(kMaxWidth) / f.width, double(kMaxHeight) / f.height});
      wr.w = conv.w = uint32_t(f.width * k) & ~1u;
      wr.h = conv.h = uint32_t(f.height * k) & ~1u;
      path = NewFile("videos", ".mp4");
      opened = !path.empty() && (OpenWriter(wr, path, true) || OpenWriter(wr, path, false));
      if (!opened) {
        tap::Release(f.slot);
        failed = true;
        break;
      }
      start_us = last_us = f.time_us;
      g_start_us.store(start_us);
      std::lock_guard lock(g_audio_mutex);
      g_audio.clear();
      rex::audio::ac6_audio_tap.store(&AudioTap, std::memory_order_release);
    }
    if (!opened) continue;
    {
      std::lock_guard lock(g_audio_mutex);
      pcm.swap(g_audio);
      g_audio.clear();
    }
    const uint64_t elapsed = uint64_t(NowUs() - start_us) * kAudioRate / 1000000;
    if (!pcm.empty()) {
      const size_t n = pcm.size() / 2;
      pad_audio(elapsed > n ? elapsed - n : 0, kAudioRate / 10);
      if (!failed && FAILED(WriteAudio(wr, pcm.data(), n, audio_done))) failed = true;
      audio_done += n;
    } else {
      // Sin sonido (mezclador parado): que el video no se quede esperándolo.
      pad_audio(elapsed, kAudioRate / 2);
    }
    if (got) {
      const LONGLONG t = LONGLONG(f.time_us - start_us) * 10;
      if (prev && t <= prev_t) {
        tap::Release(f.slot);
        continue;
      }
      write_prev(t - prev_t);
      ComPtr<IMFMediaBuffer> buffer;
      const DWORD size = DWORD(size_t(wr.w) * wr.h * 3 / 2);
      BYTE* p = nullptr;
      HRESULT hr = MakeSample(nullptr, size, prev, buffer);
      if (SUCCEEDED(hr)) hr = buffer->Lock(&p, nullptr, nullptr);
      if (SUCCEEDED(hr)) {
        conv.Run(f, p);
        buffer->Unlock();
        hr = prev->SetSampleTime(t);
      }
      tap::Release(f.slot);
      if (FAILED(hr)) failed = true;
      prev_t = t;
      last_us = f.time_us;
    }
  }

  rex::audio::ac6_audio_tap.store(nullptr, std::memory_order_release);
  tap::enabled.store(false, std::memory_order_release);
  if (opened && !failed) {
    write_prev(166667);
    pad_audio(uint64_t(last_us - start_us) * kAudioRate / 1000000, 0);
  }
  HRESULT fin = E_FAIL;
  if (opened && !failed) fin = wr.sink->Finalize();
  wr.sink.Reset();
  prev.Reset();
  const uint64_t dropped = tap::Dropped();
  tap::Reset();
  if (started) mf.Shutdown();
  if (SUCCEEDED(co)) CoUninitialize();
  const double seconds = (last_us - start_us) / 1e6;
  if (opened) {
    REXLOG_ERROR(
        "AC6 video: {} {} ({}x{}, {:.1f} s): {} cuadros ({:.1f} por segundo), {} descartados, "
        "{:.1f} s de sonido",
        SUCCEEDED(fin) ? "guardado" : "FALLÓ", path.string(), wr.w, wr.h, seconds, frames_out,
        seconds > 0 ? frames_out / seconds : 0.0, dropped, double(audio_done) / kAudioRate);
  }
  const std::string name = "videos/" + path.filename().string();
  if (SUCCEEDED(fin)) Say("Video guardado: " + name, "Video saved: " + name);
  else if (opened) Say("No se pudo terminar el video " + name, "Could not finish the video " + name, true);
  else if (failed)
    Say("No se pudo grabar: el codificador de video de Windows no está disponible",
        "Could not record: the Windows video encoder is not available", true);
  g_recording.store(false);
}

void ToggleVideo() {
  std::lock_guard lock(g_rec_mutex);
  if (g_recording.load()) {
    if (g_encoder.request_stop())
      Say("Terminando el video...", "Finishing the video...");
    return;
  }
  if (!g_presenter) return;
  if (!mf.Load()) {
    Say("No se puede grabar: falta Media Foundation de Windows",
        "Cannot record: Windows Media Foundation is missing", true);
    return;
  }
  if (g_encoder.joinable()) g_encoder.join();
  tap::Reset();
  g_start_us.store(0);
  g_recording.store(true);
  tap::enabled.store(true, std::memory_order_release);
  g_encoder = std::jthread(EncoderMain);
  Say("Grabando. F8 para terminar", "Recording. F8 to stop");
}
#else
void Screenshot() {}
void ToggleVideo() {}
#endif

}  // namespace

void Initialize(rex::ui::Presenter* presenter) {
  g_presenter = presenter;
  // Pruebas sin teclado: la cvar hace de tecla.
  g_test_thread = std::jthread([](std::stop_token stop) {
    std::string last;
    while (!stop.stop_requested()) {
      if (const std::string a = REXCVAR_GET(ac6_media_action); a != last) {
        last = a;
        if (a.starts_with("video")) ToggleVideo();
        else if (a.starts_with("captura")) Screenshot();
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(250));
    }
  });
}

void Shutdown() {
  g_test_thread = std::jthread{};
#if defined(_WIN32)
  {
    std::lock_guard lock(g_rec_mutex);
    g_encoder.request_stop();
    if (g_encoder.joinable()) g_encoder.join();
  }
  {
    std::lock_guard lock(g_shot_mutex);
    g_shot_thread = std::jthread{};
  }
#endif
  g_presenter = nullptr;
}

void RegisterBinds() {
  rex::ui::RegisterBind("bind_ac6_video", "F8", "Grabar video", [] {
    if (REXCVAR_GET(ac6_media_keys)) ToggleVideo();
  });
  rex::ui::RegisterBind("bind_ac6_screenshot", "F12", "Captura de pantalla", [] {
    if (REXCVAR_GET(ac6_media_keys)) Screenshot();
  });
}

void UnregisterBinds() {
  rex::ui::UnregisterBind("bind_ac6_video");
  rex::ui::UnregisterBind("bind_ac6_screenshot");
}

double RecordingSeconds() {
#if defined(_WIN32)
  if (!g_recording.load()) return -1.0;
  const int64_t start = g_start_us.load();
  return start ? (NowUs() - start) / 1e6 : 0.0;
#else
  return -1.0;
#endif
}

std::string Toast() {
  std::lock_guard lock(g_toast_mutex);
  if (g_toast.empty() || Clock::now() > g_toast_until) return {};
  return g_toast;
}

}  // namespace ac6::media
