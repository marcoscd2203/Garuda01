// Saca cuadros de un MP4 con Media Foundation (sin ffmpeg) para medir el movimiento cuadro a cuadro.
//   cuadros.exe video.mp4 salida.bin inicio_s duracion_s ancho alto [png_cada]
// salida.bin: por cuadro {double tiempo_s, ancho*alto bytes de luminancia} reducido a ancho x alto.
// Con png_cada > 0 guarda además salida-NNNNN.bmp a tamaño completo cada png_cada cuadros.
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <propvarutil.h>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfreadwrite.lib")
#pragma comment(lib, "mfuuid.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "propsys.lib")

static void Bmp(const std::string& path, const BYTE* bgra, UINT w, UINT h, LONG stride) {
  FILE* f = std::fopen(path.c_str(), "wb");
  if (!f) return;
  const UINT row = (w * 3 + 3) & ~3u;
  BITMAPFILEHEADER fh{0x4D42, DWORD(54 + row * h), 0, 0, 54};
  BITMAPINFOHEADER ih{40, LONG(w), LONG(h), 1, 24};
  std::fwrite(&fh, sizeof fh, 1, f);
  std::fwrite(&ih, sizeof ih, 1, f);
  std::vector<BYTE> line(row);
  for (UINT y = 0; y < h; ++y) {
    const BYTE* s = bgra + LONG(h - 1 - y) * stride;
    for (UINT x = 0; x < w; ++x) memcpy(&line[x * 3], s + x * 4, 3);
    std::fwrite(line.data(), 1, row, f);
  }
  std::fclose(f);
}

int wmain(int argc, wchar_t** argv) {
  if (argc < 7) {
    std::fprintf(stderr, "uso: cuadros video.mp4 salida.bin inicio_s duracion_s ancho alto [bmp_cada]\n");
    return 2;
  }
  const double from = _wtof(argv[3]), length = _wtof(argv[4]);
  const UINT ow = _wtoi(argv[5]), oh = _wtoi(argv[6]);
  const int bmp_every = argc > 7 ? _wtoi(argv[7]) : 0;
  CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  MFStartup(MF_VERSION);
  IMFAttributes* attr = nullptr;
  MFCreateAttributes(&attr, 2);
  attr->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);
  IMFSourceReader* reader = nullptr;
  if (FAILED(MFCreateSourceReaderFromURL(argv[1], attr, &reader))) {
    std::fprintf(stderr, "no se pudo abrir el video\n");
    return 1;
  }
  IMFMediaType* type = nullptr;
  MFCreateMediaType(&type);
  type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
  type->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
  reader->SetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, nullptr, type);
  IMFMediaType* cur = nullptr;
  reader->GetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, &cur);
  UINT32 w = 0, h = 0;
  MFGetAttributeSize(cur, MF_MT_FRAME_SIZE, &w, &h);
  PROPVARIANT pos;
  InitPropVariantFromInt64(LONGLONG(from * 1e7), &pos);
  reader->SetCurrentPosition(GUID_NULL, pos);
  std::wstring outw(argv[2]);
  std::string out(outw.begin(), outw.end());
  FILE* f = std::fopen(out.c_str(), "wb");
  std::vector<BYTE> reduced(size_t(ow) * oh);
  int n = 0;
  for (;;) {
    DWORD stream = 0, flags = 0;
    LONGLONG ts = 0;
    IMFSample* sample = nullptr;
    if (FAILED(reader->ReadSample(MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, &stream, &flags, &ts, &sample))) break;
    if (flags & MF_SOURCE_READERF_ENDOFSTREAM) break;
    if (!sample) continue;
    const double t = ts / 1e7;
    if (t < from) { sample->Release(); continue; }
    if (t > from + length) { sample->Release(); break; }
    IMFMediaBuffer* buf = nullptr;
    sample->ConvertToContiguousBuffer(&buf);
    BYTE* p = nullptr;
    DWORD size = 0;
    buf->Lock(&p, nullptr, &size);
    const LONG stride = LONG(w) * 4;
    for (UINT y = 0; y < oh; ++y)
      for (UINT x = 0; x < ow; ++x) {
        // Media de un bloque.
        const UINT x0 = x * w / ow, x1 = (x + 1) * w / ow, y0 = y * h / oh, y1 = (y + 1) * h / oh;
        unsigned sum = 0, cnt = 0;
        for (UINT yy = y0; yy < y1; yy += 2)
          for (UINT xx = x0; xx < x1; xx += 2) {
            const BYTE* q = p + yy * stride + xx * 4;
            sum += (q[0] * 29 + q[1] * 150 + q[2] * 77) >> 8;
            ++cnt;
          }
        reduced[y * ow + x] = BYTE(cnt ? sum / cnt : 0);
      }
    if (bmp_every > 0 && n % bmp_every == 0) {
      char name[32];
      std::snprintf(name, sizeof name, "-%05d.bmp", n);
      Bmp(out.substr(0, out.size() - 4) + name, p, w, h, stride);
    }
    buf->Unlock();
    buf->Release();
    sample->Release();
    std::fwrite(&t, 8, 1, f);
    std::fwrite(reduced.data(), 1, reduced.size(), f);
    ++n;
  }
  std::fclose(f);
  std::printf("%d cuadros de %ux%u\n", n, w, h);
  return 0;
}
