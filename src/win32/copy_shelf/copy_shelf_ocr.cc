#include "win32/copy_shelf/copy_shelf_ocr.h"

#include <windows.h>

#include <roapi.h>
#include <winstring.h>
#include <wrl/client.h>
#include <wrl/wrappers/corewrappers.h>

#include <windows.foundation.h>
#include <windows.foundation.collections.h>
#include <windows.globalization.h>
#include <windows.graphics.imaging.h>
#include <windows.media.ocr.h>
#include <windows.security.cryptography.h>
#include <windows.storage.streams.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <cwchar>
#include <string>
#include <utility>
#include <vector>

#include "win32/copy_shelf/copy_shelf_model.h"

#pragma comment(lib, "runtimeobject.lib")  // RoInitialize, HSTRING
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "user32.lib")

namespace mozc {
namespace win32 {
namespace copy_shelf {
namespace {

using Microsoft::WRL::ComPtr;
using Microsoft::WRL::Wrappers::HStringReference;
namespace wf = ABI::Windows::Foundation;
namespace wfc = ABI::Windows::Foundation::Collections;
namespace wg = ABI::Windows::Globalization;
namespace wgi = ABI::Windows::Graphics::Imaging;
namespace wmo = ABI::Windows::Media::Ocr;
namespace wsc = ABI::Windows::Security::Cryptography;
namespace wss = ABI::Windows::Storage::Streams;

// The type of IAsyncInfo::get_Status's argument (AsyncStatus; its namespace
// differs between SDK versions). 0 = Started, 1 = Completed.
template <typename T>
struct OutArg;
template <typename C, typename A>
struct OutArg<HRESULT (STDMETHODCALLTYPE C::*)(A*)> {
  using type = A;
};
using AsyncStatusT = OutArg<decltype(&wf::IAsyncInfo::get_Status)>::type;

// Pictures larger than this many pixels (after any scaling) are not read.
constexpr int64_t kMaxPixels = 40ll * 1000 * 1000;
constexpr uint32_t kDefaultMaxDimension = 2600;

template <typename T, size_t N>
HRESULT Factory(const wchar_t (&class_name)[N], ComPtr<T>* out) {
  return ::RoGetActivationFactory(
      HStringReference(class_name).Get(), __uuidof(T),
      reinterpret_cast<void**>(out->ReleaseAndGetAddressOf()));
}

class Engine {
 public:
  bool Init() {
    ComPtr<wmo::IOcrEngineStatics> statics;
    if (FAILED(Factory(RuntimeClass_Windows_Media_Ocr_OcrEngine, &statics)) ||
        statics == nullptr) {
      return false;
    }
    UINT32 max_dim = 0;
    if (SUCCEEDED(statics->get_MaxImageDimension(&max_dim)) && max_dim > 0) {
      max_dim_ = max_dim;
    }
    // Japanese first; otherwise the languages of the user's profile.
    ComPtr<wg::ILanguageFactory> languages;
    if (SUCCEEDED(Factory(RuntimeClass_Windows_Globalization_Language,
                          &languages)) &&
        languages != nullptr) {
      for (const wchar_t* tag : {L"ja", L"ja-JP"}) {
        ComPtr<wg::ILanguage> language;
        boolean supported = false;
        if (FAILED(languages->CreateLanguage(
                HStringReference(tag, static_cast<unsigned int>(
                                          std::wcslen(tag)))
                    .Get(),
                &language)) ||
            language == nullptr ||
            FAILED(statics->IsLanguageSupported(language.Get(), &supported)) ||
            !supported) {
          continue;
        }
        if (SUCCEEDED(statics->TryCreateFromLanguage(language.Get(),
                                                     &engine_)) &&
            engine_ != nullptr) {
          break;
        }
      }
    }
    if (engine_ == nullptr) {
      statics->TryCreateFromUserProfileLanguages(&engine_);
    }
    if (engine_ == nullptr) return false;
    if (FAILED(Factory(RuntimeClass_Windows_Graphics_Imaging_SoftwareBitmap,
                       &bitmaps_)) ||
        FAILED(Factory(RuntimeClass_Windows_Security_Cryptography_CryptographicBuffer,
                       &buffers_)) ||
        bitmaps_ == nullptr || buffers_ == nullptr) {
      engine_.Reset();
      return false;
    }
    return true;
  }

  void Reset() {
    engine_.Reset();
    bitmaps_.Reset();
    buffers_.Reset();
  }

  uint32_t max_dimension() const { return max_dim_; }

  // |bgra|: 32-bit top-down pixels.
  OcrStatus Recognize(std::vector<uint8_t>* bgra, int width, int height,
                      const std::atomic<bool>& stop,
                      std::vector<std::wstring>* lines) {
    if (engine_ == nullptr) return OcrStatus::kUnavailable;
    ComPtr<wss::IBuffer> buffer;
    if (FAILED(buffers_->CreateFromByteArray(static_cast<UINT32>(bgra->size()),
                                             bgra->data(), &buffer)) ||
        buffer == nullptr) {
      return OcrStatus::kFailed;
    }
    ComPtr<wgi::ISoftwareBitmap> bitmap;
    // Bgra8 = 87, BitmapAlphaMode Ignore = 2.
    if (FAILED(bitmaps_->CreateCopyWithAlphaFromBuffer(
            buffer.Get(), static_cast<wgi::BitmapPixelFormat>(87), width,
            height, static_cast<wgi::BitmapAlphaMode>(2), &bitmap)) ||
        bitmap == nullptr) {
      return OcrStatus::kFailed;
    }
    ComPtr<wf::IAsyncOperation<wmo::OcrResult*>> op;
    if (FAILED(engine_->RecognizeAsync(bitmap.Get(), &op)) || op == nullptr) {
      return OcrStatus::kFailed;
    }
    ComPtr<wf::IAsyncInfo> info;
    if (FAILED(op.As(&info)) || info == nullptr) return OcrStatus::kFailed;
    // Waited for here (this thread does nothing else); at most 30 s.
    const auto until =
        std::chrono::steady_clock::now() + std::chrono::seconds(30);
    AsyncStatusT status = static_cast<AsyncStatusT>(0);
    for (;;) {
      if (FAILED(info->get_Status(&status))) return OcrStatus::kFailed;
      if (static_cast<int>(status) != 0) break;  // no longer Started
      if (stop.load() || std::chrono::steady_clock::now() > until) {
        info->Cancel();
        return OcrStatus::kFailed;
      }
      ::Sleep(10);
    }
    if (static_cast<int>(status) != 1) return OcrStatus::kFailed;
    ComPtr<wmo::IOcrResult> result;
    if (FAILED(op->GetResults(&result)) || result == nullptr) {
      return OcrStatus::kFailed;
    }
    ComPtr<wfc::IVectorView<wmo::OcrLine*>> found;
    if (FAILED(result->get_Lines(&found)) || found == nullptr) {
      return OcrStatus::kFailed;
    }
    unsigned int count = 0;
    found->get_Size(&count);
    for (unsigned int i = 0; i < count; ++i) {
      ComPtr<wmo::IOcrLine> line;
      if (FAILED(found->GetAt(i, &line)) || line == nullptr) continue;
      HSTRING text = nullptr;
      if (FAILED(line->get_Text(&text))) continue;
      UINT32 length = 0;
      const wchar_t* raw = ::WindowsGetStringRawBuffer(text, &length);
      if (raw != nullptr && length > 0) lines->emplace_back(raw, length);
      ::WindowsDeleteString(text);
    }
    return OcrStatus::kOk;
  }

 private:
  ComPtr<wmo::IOcrEngine> engine_;
  ComPtr<wgi::ISoftwareBitmapStatics> bitmaps_;
  ComPtr<wsc::ICryptographicBufferStatics> buffers_;
  uint32_t max_dim_ = kDefaultMaxDimension;
};

// Draws the job's picture into 32-bit top-down BGRA pixels of |out_w| x
// |out_h| (smoothly scaled, on white), with every alpha byte 255.
bool DrawPixels(const OcrJob& job, int out_w, int out_h,
                std::vector<uint8_t>* out) {
  BITMAPINFO dst = {};
  dst.bmiHeader.biSize = sizeof(dst.bmiHeader);
  dst.bmiHeader.biWidth = out_w;
  dst.bmiHeader.biHeight = -out_h;
  dst.bmiHeader.biPlanes = 1;
  dst.bmiHeader.biBitCount = 32;
  dst.bmiHeader.biCompression = BI_RGB;
  void* bits = nullptr;
  HBITMAP bmp =
      ::CreateDIBSection(nullptr, &dst, DIB_RGB_COLORS, &bits, nullptr, 0);
  if (bmp == nullptr || bits == nullptr) {
    if (bmp != nullptr) ::DeleteObject(bmp);
    return false;
  }
  HDC mem = ::CreateCompatibleDC(nullptr);
  if (mem == nullptr) {
    ::DeleteObject(bmp);
    return false;
  }
  HGDIOBJ old = ::SelectObject(mem, bmp);
  RECT all = {0, 0, out_w, out_h};
  ::FillRect(mem, &all, static_cast<HBRUSH>(::GetStockObject(WHITE_BRUSH)));
  ::SetStretchBltMode(mem, HALFTONE);
  ::SetBrushOrgEx(mem, 0, 0, nullptr);
  int drawn = 0;
  if (job.screen) {
    BITMAPINFO src = dst;
    src.bmiHeader.biWidth = job.width;
    src.bmiHeader.biHeight = -job.height;
    drawn = ::StretchDIBits(mem, 0, 0, out_w, out_h, 0, 0, job.width,
                            job.height, job.pixels.data(), &src,
                            DIB_RGB_COLORS, SRCCOPY);
  } else {
    DibInfo info;
    if (ParseDibHeader(job.dib, &info)) {
      drawn = ::StretchDIBits(
          mem, 0, 0, out_w, out_h, 0, 0, info.width, info.height,
          job.dib.data() + info.bits_offset,
          reinterpret_cast<const BITMAPINFO*>(job.dib.data()), DIB_RGB_COLORS,
          SRCCOPY);
    }
  }
  ::GdiFlush();
  bool ok = drawn != 0 && drawn != GDI_ERROR;
  if (ok) {
    const size_t size = static_cast<size_t>(out_w) * out_h * 4;
    out->assign(static_cast<const uint8_t*>(bits),
                static_cast<const uint8_t*>(bits) + size);
    for (size_t i = 3; i < size; i += 4) (*out)[i] = 0xFF;
  }
  ::SelectObject(mem, old);
  ::DeleteDC(mem);
  ::DeleteObject(bmp);
  return ok;
}

// The size the picture is read at: no side over the engine's limit; small
// text from the screen made two or three times larger (OCR reads it better).
void ReadSize(const OcrJob& job, uint32_t max_dim, int* w, int* h) {
  int sw = job.width;
  int sh = job.height;
  if (!job.screen) {
    DibInfo info;
    if (ParseDibHeader(job.dib, &info)) {
      sw = info.width;
      sh = info.height;
    }
  }
  double k = 1.0;
  if (job.screen) {
    k = sh <= 120 ? 3.0 : (sh <= 320 ? 2.0 : 1.0);
  } else if (sh < 60) {
    k = 2.0;
  }
  const int longest = std::max(1, std::max(sw, sh));
  k = std::min(k, static_cast<double>(max_dim) / longest);
  *w = std::max(1, static_cast<int>(sw * k + 0.5));
  *h = std::max(1, static_cast<int>(sh * k + 0.5));
}

}  // namespace

void OcrQueue::SetTarget(HWND notify, UINT message) {
  std::lock_guard<std::mutex> lock(mutex_);
  notify_ = notify;
  message_ = message;
}

void OcrQueue::Add(OcrJob job) {
  std::thread old;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (job.screen) {
      jobs_.push_front(std::move(job));
    } else {
      jobs_.push_back(std::move(job));
    }
    if (running_) {
      wake_.notify_all();
      return;
    }
    running_ = true;
    stop_ = false;
    old = std::move(thread_);
  }
  // A thread that ended after being idle: wait for its last steps.
  if (old.joinable()) old.join();
  std::lock_guard<std::mutex> lock(mutex_);
  thread_ = std::thread(&OcrQueue::Run, this);
}

void OcrQueue::Forget(uint64_t id) {
  std::lock_guard<std::mutex> lock(mutex_);
  jobs_.erase(std::remove_if(jobs_.begin(), jobs_.end(),
                             [id](const OcrJob& j) {
                               return !j.screen && j.id == id;
                             }),
              jobs_.end());
}

void OcrQueue::Stop() {
  std::thread t;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    stop_ = true;
    jobs_.clear();
    t = std::move(thread_);
  }
  wake_.notify_all();
  if (t.joinable()) t.join();
  std::lock_guard<std::mutex> lock(mutex_);
  running_ = false;
  stop_ = false;
}

void OcrQueue::Run() {
  ::SetThreadPriority(::GetCurrentThread(), THREAD_PRIORITY_LOWEST);
  const HRESULT ro = ::RoInitialize(RO_INIT_MULTITHREADED);
  Engine engine;
  bool tried = false;
  bool ready = false;
  for (;;) {
    OcrJob job;
    HWND notify = nullptr;
    UINT message = 0;
    {
      std::unique_lock<std::mutex> lock(mutex_);
      const bool woke = wake_.wait_for(lock, std::chrono::minutes(2), [this] {
        return stop_.load() || !jobs_.empty();
      });
      if (!woke || stop_.load()) {
        running_ = false;  // idle for two minutes, or asked to stop
        break;
      }
      job = std::move(jobs_.front());
      jobs_.pop_front();
      notify = notify_;
      message = message_;
    }
    if (!tried) {
      tried = true;
      ready = SUCCEEDED(ro) && engine.Init();
      availability_ = ready ? 1 : 0;
    }
    auto* done = new OcrDone();
    done->id = job.id;
    done->screen = job.screen;
    if (!ready) {
      done->status = OcrStatus::kUnavailable;
    } else {
      // The screen: someone is waiting. Pictures: in the background.
      ::SetThreadPriority(::GetCurrentThread(), job.screen
                                                    ? THREAD_PRIORITY_NORMAL
                                                    : THREAD_PRIORITY_LOWEST);
      int w = 0, h = 0;
      ReadSize(job, engine.max_dimension(), &w, &h);
      std::vector<uint8_t> pixels;
      if (static_cast<int64_t>(w) * h > kMaxPixels || w < 8 || h < 8 ||
          !DrawPixels(job, w, h, &pixels)) {
        done->status = OcrStatus::kFailed;
      } else {
        job.dib.clear();
        job.dib.shrink_to_fit();
        job.pixels.clear();
        job.pixels.shrink_to_fit();
        done->status = engine.Recognize(&pixels, w, h, stop_, &done->lines);
      }
    }
    if (notify == nullptr ||
        !::PostMessageW(notify, message, 0, reinterpret_cast<LPARAM>(done))) {
      delete done;
    }
  }
  engine.Reset();
  if (SUCCEEDED(ro)) ::RoUninitialize();
}

}  // namespace copy_shelf
}  // namespace win32
}  // namespace mozc
