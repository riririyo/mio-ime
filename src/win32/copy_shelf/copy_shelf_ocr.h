// sakiyomi copy shelf (コピー棚), round 16: reading text in pictures with
// Windows' own OCR (Windows.Media.Ocr, built into Windows 10 / 11, offline).
// Kept in its own file so that a missing OCR (no language pack, an old
// Windows) only means "no text": nothing else depends on it.
//
// The work runs on one background thread (started when the first job comes,
// gone again after two idle minutes). Results come back to a window as a
// posted message whose lParam is a new OcrDone (the window deletes it).

#ifndef MOZC_WIN32_COPY_SHELF_COPY_SHELF_OCR_H_
#define MOZC_WIN32_COPY_SHELF_COPY_SHELF_OCR_H_

#include <windows.h>

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace mozc {
namespace win32 {
namespace copy_shelf {

enum class OcrStatus {
  kOk,           // read (|lines| may be empty: no text found)
  kUnavailable,  // this PC has no OCR (no recognizer language installed)
  kFailed,       // the picture could not be read
};

struct OcrJob {
  // A picture card: its id and its packed DIB. The screen: |screen| true and
  // 32-bit top-down BGRA pixels in |pixels| (|width| x |height|).
  uint64_t id = 0;
  bool screen = false;
  std::vector<uint8_t> dib;
  std::vector<uint8_t> pixels;
  int width = 0;
  int height = 0;
};

struct OcrDone {
  uint64_t id = 0;
  bool screen = false;
  OcrStatus status = OcrStatus::kFailed;
  std::vector<std::wstring> lines;
};

class OcrQueue {
 public:
  OcrQueue() = default;
  OcrQueue(const OcrQueue&) = delete;
  OcrQueue& operator=(const OcrQueue&) = delete;
  ~OcrQueue() { Stop(); }

  // Where the results go: PostMessage(|notify|, |message|, 0, OcrDone*).
  void SetTarget(HWND notify, UINT message);
  // A screen job goes before the pictures waiting.
  void Add(OcrJob job);
  // Forgets the waiting picture jobs of a card that is gone.
  void Forget(uint64_t id);
  // Ends the thread (waits for it; a running read is cancelled).
  void Stop();
  // 1: OCR works on this PC, 0: it does not, -1: not known yet (known after
  // the first job).
  int availability() const { return availability_.load(); }

 private:
  void Run();

  HWND notify_ = nullptr;
  UINT message_ = 0;
  std::mutex mutex_;
  std::condition_variable wake_;
  std::deque<OcrJob> jobs_;
  std::thread thread_;
  bool running_ = false;  // the thread is in Run() (under mutex_)
  std::atomic<bool> stop_{false};
  std::atomic<int> availability_{-1};
};

}  // namespace copy_shelf
}  // namespace win32
}  // namespace mozc

#endif  // MOZC_WIN32_COPY_SHELF_COPY_SHELF_OCR_H_
