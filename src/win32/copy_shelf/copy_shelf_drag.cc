#include "win32/copy_shelf/copy_shelf_drag.h"

#include <windows.h>

#include <objbase.h>
#include <wincodec.h>

#include <cstdint>
#include <string>
#include <vector>

#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "windowscodecs.lib")

namespace mozc {
namespace win32 {
namespace copy_shelf {
namespace {

// Releases a COM pointer at the end of the scope.
template <typename T>
struct ComHolder {
  T* p = nullptr;
  ~ComHolder() {
    if (p != nullptr) p->Release();
  }
};

// The drag waits for the file. Choosing a filter for every row (the default)
// is most of the time for a large picture: one fixed cheap filter is used. A
// writer that does not take the option keeps its default.
void UseOneFilter(IPropertyBag2* options) {
  if (options == nullptr) return;
  wchar_t name[] = L"FilterOption";
  PROPBAG2 property = {};
  property.pstrName = name;
  VARIANT value = {};
  value.vt = VT_UI1;
  value.bVal = WICPngFilterSub;
  options->Write(1, &property, &value);
}

bool EncodePng(const std::vector<uint8_t>& bmp, const std::wstring& path) {
  ComHolder<IWICImagingFactory> factory;
  if (FAILED(::CoCreateInstance(CLSID_WICImagingFactory, nullptr,
                                CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&factory.p)))) {
    return false;
  }
  ComHolder<IWICStream> in;
  if (FAILED(factory.p->CreateStream(&in.p)) ||
      FAILED(in.p->InitializeFromMemory(const_cast<BYTE*>(bmp.data()),
                                        static_cast<DWORD>(bmp.size())))) {
    return false;
  }
  ComHolder<IWICBitmapDecoder> decoder;
  ComHolder<IWICBitmapFrameDecode> source;
  if (FAILED(factory.p->CreateDecoderFromStream(
          in.p, nullptr, WICDecodeMetadataCacheOnDemand, &decoder.p)) ||
      FAILED(decoder.p->GetFrame(0, &source.p))) {
    return false;
  }
  ComHolder<IWICStream> out;
  ComHolder<IWICBitmapEncoder> encoder;
  ComHolder<IWICBitmapFrameEncode> frame;
  ComHolder<IPropertyBag2> options;
  return SUCCEEDED(factory.p->CreateStream(&out.p)) &&
         SUCCEEDED(out.p->InitializeFromFilename(path.c_str(),
                                                 GENERIC_WRITE)) &&
         SUCCEEDED(factory.p->CreateEncoder(GUID_ContainerFormatPng, nullptr,
                                            &encoder.p)) &&
         SUCCEEDED(encoder.p->Initialize(out.p, WICBitmapEncoderNoCache)) &&
         SUCCEEDED(encoder.p->CreateNewFrame(&frame.p, &options.p)) &&
         (UseOneFilter(options.p),
          SUCCEEDED(frame.p->Initialize(options.p))) &&
         SUCCEEDED(frame.p->WriteSource(source.p, nullptr)) &&
         SUCCEEDED(frame.p->Commit()) && SUCCEEDED(encoder.p->Commit());
}

}  // namespace

bool SaveBmpAsPng(const std::vector<uint8_t>& bmp, const std::wstring& path) {
  if (bmp.empty() || path.empty()) return false;
  // The encoder and its file are released before a failed file is removed.
  if (EncodePng(bmp, path)) return true;
  ::DeleteFileW(path.c_str());
  return false;
}

bool DeleteDragFiles(const std::wstring& dir, uint32_t min_age_seconds) {
  if (dir.empty()) return false;
  WIN32_FIND_DATAW found = {};
  const HANDLE find = ::FindFirstFileW((dir + L"\\*.png").c_str(), &found);
  if (find == INVALID_HANDLE_VALUE) return false;
  FILETIME now_time = {};
  ::GetSystemTimeAsFileTime(&now_time);
  const auto ticks = [](const FILETIME& t) {
    return (static_cast<uint64_t>(t.dwHighDateTime) << 32) | t.dwLowDateTime;
  };
  constexpr uint64_t kTicksPerSecond = 10'000'000;
  bool remain = false;
  do {
    if (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
    const uint64_t age = ticks(now_time) - ticks(found.ftLastWriteTime);
    if ((min_age_seconds != 0 &&
         age < min_age_seconds * kTicksPerSecond) ||
        !::DeleteFileW((dir + L"\\" + found.cFileName).c_str())) {
      remain = true;  // still young, or open in another program
    }
  } while (::FindNextFileW(find, &found));
  ::FindClose(find);
  return remain;
}

}  // namespace copy_shelf
}  // namespace win32
}  // namespace mozc
