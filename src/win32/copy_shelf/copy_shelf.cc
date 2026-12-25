#include "win32/copy_shelf/copy_shelf.h"

#include <windows.h>

#include <commctrl.h>
#include <ole2.h>
#include <shellapi.h>
#include <shlobj.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <cwchar>
#include <iterator>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "base/const.h"
#include "base/sakiyomi_process_names.h"
#include "base/file_util.h"
#include "base/process.h"
#include "base/system_util.h"
#include "base/win32/wide_char.h"
#include "client/client.h"
#include "client/client_interface.h"
#include "config/config_handler.h"
#include "protocol/commands.pb.h"
#include "protocol/config.pb.h"
#include "win32/copy_shelf/copy_shelf_drag.h"
#include "win32/copy_shelf/copy_shelf_ipc.h"
#include "win32/copy_shelf/copy_shelf_model.h"
#include "win32/copy_shelf/copy_shelf_ocr.h"

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "comctl32.lib")  // the tooltip of the pins
#pragma comment(lib, "msimg32.lib")   // AlphaBlend: the dimmed screen

namespace mozc {
namespace win32 {
namespace copy_shelf {
namespace {

constexpr wchar_t kHandleClass[] = L"SakiyomiCopyShelfHandle";
constexpr wchar_t kPanelClass[] = L"SakiyomiCopyShelfPanel";
// 「画面から取る」: the whole screen, dimmed, to drag the area over.
constexpr wchar_t kOverlayClass[] = L"SakiyomiCopyShelfScreenText";
constexpr wchar_t kShelfTitle[] = L"mio コピー棚";
constexpr char kPlaceFile[] = "copy_shelf_place.txt";
// The pinned cards (round 15): the list, and the folder of their pictures.
constexpr char kSavedPinsFile[] = "copy_shelf_pins.txt";
constexpr char kSavedPinsDir[] = "copy_shelf_pins";
// The old blue pins (round 14 and before): moved onto the shelf once, then
// renamed to copy_pins.tsv.old.
constexpr char kOldPinsFile[] = "copy_pins.tsv";
constexpr char kOldPinsDone[] = "copy_pins.tsv.old";

constexpr UINT kTrayMessage = WM_APP + 1;
constexpr UINT kDownloadMessage = WM_APP + 2;  // lParam: new std::wstring*
// Posted to the shelf by the in-place edit box: wParam 1 = save, 0 = cancel;
// lParam = the edit's serial number (older edits are ignored).
constexpr UINT kEditDoneMessage = WM_APP + 3;
// From the OCR thread: lParam = new OcrDone*.
constexpr UINT kOcrMessage = WM_APP + 4;
// 「画面から取る」 ends without reading (Esc, right click, another window).
constexpr UINT kCaptureCancelMessage = WM_APP + 5;
// Esc while cards are chosen for まとめて貼る (only while the mouse is
// over the shelf).
constexpr int kHotKeyEsc = 1;
// From a fill box field: wParam 1 = 「コピー」 (Enter), 0 = cancel (Esc).
constexpr UINT kFillDoneMessage = WM_APP + 6;
// The search box got the keyboard focus from a click: the shelf takes the
// keyboard (posted, so it is not done inside WM_SETFOCUS).
constexpr UINT kTakeKeyboardMessage = WM_APP + 7;
// The box of a 定型文 is gone: the shelf goes back to its own height (posted,
// as the box can go away inside Layout()).
constexpr UINT kRelayoutMessage = WM_APP + 8;
constexpr UINT kTrayId = 1;

constexpr UINT_PTR kTimerRetry = 1;      // clipboard busy: read again
constexpr UINT_PTR kTimerTick = 2;       // 250 ms while open / glowing
constexpr UINT_PTR kTimerFade = 3;       // 25 ms opacity steps
constexpr UINT_PTR kTimerFlash = 4;      // end of a card message
constexpr UINT_PTR kTimerWatch = 5;      // 2 s: full screen, top-most
constexpr UINT_PTR kTimerDownloads = 6;  // 1 s while downloads are pending
constexpr UINT_PTR kTimerAnim = 7;       // 15 ms steps while opening / closing
constexpr UINT_PTR kTimerNotice = 8;     // end of a message on the shelf
constexpr UINT_PTR kTimerDragFiles = 9;  // delete dragged-out pictures
// How long a program that took a dragged picture has to read its file (a
// browser reads an upload only when it sends it).
constexpr uint32_t kDragFileSeconds = 10 * 60;
constexpr const char kDragFolder[] = "copy_shelf_drag";

constexpr int kMaxReadRetries = 6;
constexpr uint64_t kLeaveDelayMs = 900;
constexpr uint64_t kGlowMs = 1600;
constexpr uint64_t kShowMinMs = 8000;
// The shelf grows out of the handle / shrinks back into it.
constexpr uint64_t kAnimMs = 180;

// Opacity (0-255).
constexpr int kPanelRestAlpha = 224;  // about 88%
constexpr int kFullAlpha = 255;
constexpr int kHandleEmptyAlpha = 70;  // nearly invisible
constexpr int kHandleRestAlpha = 200;
constexpr int kFadeStep = 32;

// Menu commands.
constexpr UINT kCmdOpen = 1;
constexpr UINT kCmdToggle = 2;
constexpr UINT kCmdCloseAll = 3;
constexpr UINT kCmdSettings = 4;
constexpr UINT kCmdKeepOpen = 5;
constexpr UINT kCmdHome = 6;
constexpr UINT kCmdStayClosed = 7;
constexpr UINT kCmdHideHandle = 8;
constexpr UINT kCmdClickOnly = 9;
// The right-click menu of a card.
constexpr UINT kCmdCardCopy = 20;
constexpr UINT kCmdCardEdit = 21;
constexpr UINT kCmdCardPin = 22;
constexpr UINT kCmdCardRemove = 24;
constexpr UINT kCmdCardTemplate = 25;

// Sizes at 96 DPI.
constexpr int kCardW = 372;
constexpr int kCardH = 52;
constexpr int kHeaderH = 36;
constexpr int kGap = 4;
constexpr int kButtonW = 36;  // the close button in the header
constexpr int kGripW = 22;    // the six-dot grip at the left of a card
constexpr int kPinW = 26;     // the push pin at the right of a card
constexpr int kPinH = 30;
constexpr int kResizeBand = 5;     // edges that resize the shelf
constexpr int kResizeCorner = 14;  // corners that resize both ways
constexpr int kMinPanelW = 240;
constexpr int kMinPanelH = 112;  // the header and one card
constexpr int kRadius = 10;
constexpr int kHandleLen = 64;
constexpr int kHandleThick = 16;
constexpr int kHandleGap = 6;  // between the handle and the shelf
constexpr int kMargin = 12;
constexpr int kSnap = 48;
constexpr int kIcon = 32;
constexpr int kThumb = 40;
constexpr int kThumbPixels = 96;  // stored thumbnail size
// Round 16.
constexpr int kSearchH = 28;      // the search box under the header
constexpr int kSearchGap = 6;     // between the search box and the cards
constexpr int kCaptureW = 108;    // 「画面から取る」 in the header
constexpr int kCheckW = 22;       // the round check left of the pin
constexpr int kBarH = 44;         // the まとめて貼る bar at the bottom
constexpr int kFillLabelW = 84;   // the names in the 定型文 fill box
constexpr int kFillFieldH = 26;
constexpr size_t kMaxFillFields = 8;
constexpr uint64_t kNoticeMs = 2600;
constexpr uint64_t kLongNoticeMs = 9000;

constexpr wchar_t kOcrUnavailableText[] =
    L"この PC では文字の読み取りが使えません。Windows の設定で日本語の言語"
    L"パックを追加すると使えるようになります。";
constexpr wchar_t kNoTextFoundText[] = L"文字が見つかりませんでした";
constexpr wchar_t kTemplateHintText[] =
    L"{宛名} のように書くと、使うときに穴埋めできます";

constexpr COLORREF kWhite = RGB(0xFF, 0xFF, 0xFF);  // on blue, on red
constexpr COLORREF kGlow = RGB(0x4E, 0x82, 0xFF);
constexpr COLORREF kCloseHot = RGB(0xE8, 0x11, 0x23);  // as a window's ×

// The colors of the shelf: the same as in the settings
// (gui/config_dialog/mio_style.cc), light and dark.
struct Look {
  COLORREF paper;        // the shelf
  COLORREF card;         // a card, a text box
  COLORREF hover;        // a card or a button under the mouse
  COLORREF line;         // the edge of the shelf and of a text box
  COLORREF ink;          // text
  COLORREF sub;          // second text, icons
  COLORREF faint;        // pins, grips and circles at rest
  COLORREF accent;       // mio's blue for text and lines
  COLORREF accent_fill;  // mio's blue under white text
  COLORREF accent_soft;  // chosen cards, messages
  COLORREF danger;       // a file that is gone, a copy that failed
  COLORREF handle_empty;
  COLORREF handle_rest;
};

constexpr Look kLightLook = {
    RGB(0xF3, 0xF5, 0xF8), RGB(0xFF, 0xFF, 0xFF), RGB(0xEB, 0xF0, 0xFE),
    RGB(0xD9, 0xDF, 0xE7), RGB(0x1A, 0x1F, 0x27), RGB(0x57, 0x61, 0x70),
    RGB(0x9A, 0xA3, 0xB0), RGB(0x2F, 0x5B, 0xEA), RGB(0x2F, 0x5B, 0xEA),
    RGB(0xE6, 0xEC, 0xFD), RGB(0xB3, 0x26, 0x1E), RGB(0xC3, 0xC8, 0xD3),
    RGB(0x7F, 0x97, 0xE6)};
constexpr Look kDarkLook = {
    RGB(0x1A, 0x1D, 0x22), RGB(0x24, 0x28, 0x2F), RGB(0x2F, 0x35, 0x40),
    RGB(0x3A, 0x40, 0x4B), RGB(0xF0, 0xF2, 0xF5), RGB(0xAC, 0xB4, 0xC0),
    RGB(0x70, 0x78, 0x85), RGB(0x9A, 0xB0, 0xFF), RGB(0x3F, 0x66, 0xE8),
    RGB(0x29, 0x34, 0x55), RGB(0xFF, 0xA3, 0x99), RGB(0x5A, 0x62, 0x70),
    RGB(0x4A, 0x65, 0xC4)};

// Whether Windows shows apps in dark colors (Settings > Personalization).
bool DarkApps() {
  DWORD light = 1;
  DWORD size = sizeof(light);
  return ::RegGetValueW(
             HKEY_CURRENT_USER,
             L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes"
             L"\\Personalize",
             L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light,
             &size) == ERROR_SUCCESS &&
         light == 0;
}

// Resize zones of the shelf (bits).
constexpr int kZoneLeft = 1;
constexpr int kZoneRight = 2;
constexpr int kZoneTop = 4;
constexpr int kZoneBottom = 8;

// FOLDERID_Downloads, written out so that no extra GUID library is needed.
constexpr GUID kFolderIdDownloads = {
    0x374de290, 0x123f, 0x4565, {0x91, 0x64, 0x39, 0xc4, 0x92, 0x5e, 0x46, 0x7b}};

COLORREF Blend(COLORREF from, COLORREF to, double t) {
  const auto mix = [t](int a, int b) {
    return static_cast<int>(a + (b - a) * t + 0.5);
  };
  return RGB(mix(GetRValue(from), GetRValue(to)),
             mix(GetGValue(from), GetGValue(to)),
             mix(GetBValue(from), GetBValue(to)));
}

std::string ProfilePath(const char* name) {
  return FileUtil::JoinPath(SystemUtil::GetUserProfileDirectory(), name);
}

// Writes through a temporary file so that a reader never sees half a file.
bool WriteFileAtomically(const std::string& path, const std::string& data) {
  const std::string tmp = path + ".tmp";
  if (!FileUtil::SetContents(tmp, data).ok()) return false;
  if (!FileUtil::AtomicRename(tmp, path).ok()) {
    FileUtil::UnlinkIfExists(tmp).IgnoreError();
    return false;
  }
  return true;
}

// ---------------------------------------------------------------------------
// Clipboard / drag data.
// ---------------------------------------------------------------------------

using Bytes = std::vector<uint8_t>;

struct ClipItem {
  UINT format = 0;
  Bytes bytes;
};

UINT PreferredDropEffectFormat() {
  static const UINT format =
      ::RegisterClipboardFormatW(L"Preferred DropEffect");
  return format;
}

Bytes UnicodeTextBytes(const std::wstring& text) {
  Bytes out((text.size() + 1) * sizeof(wchar_t), 0);
  std::memcpy(out.data(), text.c_str(), text.size() * sizeof(wchar_t));
  return out;
}

Bytes AnsiTextBytes(const std::wstring& text) {
  const int n = ::WideCharToMultiByte(CP_ACP, 0, text.c_str(), -1, nullptr, 0,
                                      nullptr, nullptr);
  if (n <= 0) return Bytes(1, 0);
  Bytes out(static_cast<size_t>(n), 0);
  ::WideCharToMultiByte(CP_ACP, 0, text.c_str(), -1,
                        reinterpret_cast<char*>(out.data()), n, nullptr,
                        nullptr);
  return out;
}

// DROPFILES followed by the wide paths, each ending with a NUL, and one more
// NUL at the end.
Bytes HDropBytes(const std::vector<std::wstring>& paths) {
  size_t chars = 1;
  for (const std::wstring& p : paths) chars += p.size() + 1;
  Bytes out(sizeof(DROPFILES) + chars * sizeof(wchar_t), 0);
  DROPFILES* df = reinterpret_cast<DROPFILES*>(out.data());
  df->pFiles = sizeof(DROPFILES);
  df->fWide = TRUE;
  wchar_t* dst = reinterpret_cast<wchar_t*>(out.data() + sizeof(DROPFILES));
  for (const std::wstring& p : paths) {
    std::memcpy(dst, p.c_str(), p.size() * sizeof(wchar_t));
    dst += p.size() + 1;
  }
  return out;
}

Bytes DwordBytes(DWORD value) {
  Bytes out(sizeof(DWORD), 0);
  std::memcpy(out.data(), &value, sizeof(DWORD));
  return out;
}

std::vector<ClipItem> TextItems(const std::wstring& text) {
  return {{CF_UNICODETEXT, UnicodeTextBytes(text)},
          {CF_TEXT, AnsiTextBytes(text)}};
}

std::vector<ClipItem> FileItems(const std::vector<std::wstring>& paths) {
  return {{CF_HDROP, HDropBytes(paths)},
          {PreferredDropEffectFormat(), DwordBytes(DROPEFFECT_COPY)}};
}

std::vector<ClipItem> ImageItems(const Bytes& dib) {
  return {{CF_DIB, dib}};
}

std::wstring DragFolderPath() {
  return Utf8ToWide(ProfilePath(kDragFolder));
}

// Writes the picture as a PNG file for one drag. "" when it could not.
std::wstring WriteDragImage(const Bytes& dib) {
  const std::wstring dir = DragFolderPath();
  if (!::CreateDirectoryW(dir.c_str(), nullptr) &&
      ::GetLastError() != ERROR_ALREADY_EXISTS) {
    return L"";
  }
  SYSTEMTIME t = {};
  ::GetLocalTime(&t);
  // Year to milliseconds: 画像-20260131-093005-042.png
  const auto digits = [](int value, size_t width) {
    std::wstring text = std::to_wstring(value);
    while (text.size() < width) text.insert(0, 1, L'0');
    return text;
  };
  const std::wstring name = L"\\画像-" + digits(t.wYear, 4) +
                            digits(t.wMonth, 2) + digits(t.wDay, 2) + L"-" +
                            digits(t.wHour, 2) + digits(t.wMinute, 2) +
                            digits(t.wSecond, 2) + L"-" +
                            digits(t.wMilliseconds, 3) + L".png";
  const std::wstring path = dir + name;
  return SaveBmpAsPng(BmpFileFromDib(dib), path) ? path : L"";
}

HGLOBAL ToHGlobal(const Bytes& bytes) {
  HGLOBAL mem = ::GlobalAlloc(GMEM_MOVEABLE, std::max<size_t>(1, bytes.size()));
  if (mem == nullptr) return nullptr;
  void* p = ::GlobalLock(mem);
  if (p == nullptr) {
    ::GlobalFree(mem);
    return nullptr;
  }
  if (!bytes.empty()) std::memcpy(p, bytes.data(), bytes.size());
  ::GlobalUnlock(mem);
  return mem;
}

bool ReadHGlobal(HGLOBAL mem, Bytes* out, size_t max_bytes) {
  if (mem == nullptr) return false;
  const SIZE_T size = ::GlobalSize(mem);
  if (size == 0 || size > max_bytes) return false;
  const void* p = ::GlobalLock(mem);
  if (p == nullptr) return false;
  out->assign(static_cast<const uint8_t*>(p),
              static_cast<const uint8_t*>(p) + size);
  ::GlobalUnlock(mem);
  return true;
}

std::vector<std::wstring> PathsFromHDrop(HDROP drop) {
  std::vector<std::wstring> paths;
  if (drop == nullptr) return paths;
  const UINT n = ::DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
  for (UINT i = 0; i < n && paths.size() < ShelfModel::kMaxPaths; ++i) {
    const UINT len = ::DragQueryFileW(drop, i, nullptr, 0);
    if (len == 0) continue;
    std::wstring path(len + 1, L'\0');
    const UINT got = ::DragQueryFileW(drop, i, path.data(), len + 1);
    path.resize(got);
    if (!path.empty()) paths.push_back(std::move(path));
  }
  return paths;
}

// An IDataObject that serves a fixed list of HGLOBAL formats (the drag source
// of a card). SetData from the drop target is stored too, as Explorer
// expects.
class ShelfDataObject : public IDataObject {
 public:
  explicit ShelfDataObject(std::vector<ClipItem> items)
      : items_(std::move(items)) {}

  // IUnknown
  STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
    if (ppv == nullptr) return E_POINTER;
    if (IsEqualIID(riid, __uuidof(IUnknown)) ||
        IsEqualIID(riid, __uuidof(IDataObject))) {
      *ppv = static_cast<IDataObject*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  STDMETHODIMP_(ULONG) AddRef() override { return ++refs_; }
  STDMETHODIMP_(ULONG) Release() override {
    const ULONG r = --refs_;
    if (r == 0) delete this;
    return r;
  }

  // IDataObject
  STDMETHODIMP GetData(FORMATETC* fmt, STGMEDIUM* medium) override {
    if (fmt == nullptr || medium == nullptr) return E_POINTER;
    const ClipItem* item = FindItem(fmt->cfFormat);
    if (item == nullptr) return DV_E_FORMATETC;
    if (!(fmt->tymed & TYMED_HGLOBAL)) return DV_E_TYMED;
    HGLOBAL mem = ToHGlobal(item->bytes);
    if (mem == nullptr) return E_OUTOFMEMORY;
    medium->tymed = TYMED_HGLOBAL;
    medium->hGlobal = mem;
    medium->pUnkForRelease = nullptr;
    return S_OK;
  }
  STDMETHODIMP GetDataHere(FORMATETC*, STGMEDIUM*) override {
    return E_NOTIMPL;
  }
  STDMETHODIMP QueryGetData(FORMATETC* fmt) override {
    if (fmt == nullptr) return E_POINTER;
    if (FindItem(fmt->cfFormat) == nullptr) return DV_E_FORMATETC;
    if (!(fmt->tymed & TYMED_HGLOBAL)) return DV_E_TYMED;
    return S_OK;
  }
  STDMETHODIMP GetCanonicalFormatEtc(FORMATETC*, FORMATETC* out) override {
    if (out != nullptr) out->ptd = nullptr;
    return E_NOTIMPL;
  }
  STDMETHODIMP SetData(FORMATETC* fmt, STGMEDIUM* medium,
                       BOOL release) override {
    if (fmt == nullptr || medium == nullptr) return E_POINTER;
    if (medium->tymed != TYMED_HGLOBAL) return E_NOTIMPL;
    Bytes bytes;
    ReadHGlobal(medium->hGlobal, &bytes, 1 << 20);
    bool replaced = false;
    for (ClipItem& item : items_) {
      if (item.format == fmt->cfFormat) {
        item.bytes = bytes;
        replaced = true;
      }
    }
    if (!replaced) items_.push_back({fmt->cfFormat, std::move(bytes)});
    if (release) ::ReleaseStgMedium(medium);
    return S_OK;
  }
  STDMETHODIMP EnumFormatEtc(DWORD direction, IEnumFORMATETC** out) override {
    if (out == nullptr) return E_POINTER;
    if (direction != DATADIR_GET) return E_NOTIMPL;
    std::vector<FORMATETC> formats;
    for (const ClipItem& item : items_) {
      FORMATETC f = {static_cast<CLIPFORMAT>(item.format), nullptr,
                     DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
      formats.push_back(f);
    }
    return ::SHCreateStdEnumFmtEtc(static_cast<UINT>(formats.size()),
                                   formats.data(), out);
  }
  STDMETHODIMP DAdvise(FORMATETC*, DWORD, IAdviseSink*, DWORD*) override {
    return OLE_E_ADVISENOTSUPPORTED;
  }
  STDMETHODIMP DUnadvise(DWORD) override { return OLE_E_ADVISENOTSUPPORTED; }
  STDMETHODIMP EnumDAdvise(IEnumSTATDATA**) override {
    return OLE_E_ADVISENOTSUPPORTED;
  }

 private:
  virtual ~ShelfDataObject() = default;
  const ClipItem* FindItem(CLIPFORMAT format) const {
    for (const ClipItem& item : items_) {
      if (item.format == format) return &item;
    }
    return nullptr;
  }
  ULONG refs_ = 1;
  std::vector<ClipItem> items_;
};

class ShelfDropSource : public IDropSource {
 public:
  STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
    if (ppv == nullptr) return E_POINTER;
    if (IsEqualIID(riid, __uuidof(IUnknown)) ||
        IsEqualIID(riid, __uuidof(IDropSource))) {
      *ppv = static_cast<IDropSource*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  STDMETHODIMP_(ULONG) AddRef() override { return ++refs_; }
  STDMETHODIMP_(ULONG) Release() override {
    const ULONG r = --refs_;
    if (r == 0) delete this;
    return r;
  }
  STDMETHODIMP QueryContinueDrag(BOOL escape, DWORD key_state) override {
    if (escape) return DRAGDROP_S_CANCEL;
    if (!(key_state & MK_LBUTTON)) return DRAGDROP_S_DROP;
    return S_OK;
  }
  STDMETHODIMP GiveFeedback(DWORD) override {
    return DRAGDROP_S_USEDEFAULTCURSORS;
  }

 private:
  virtual ~ShelfDropSource() = default;
  ULONG refs_ = 1;
};

// ---------------------------------------------------------------------------
// Downloads folder watch (worker thread, only while the setting is on).
// ---------------------------------------------------------------------------

class DownloadWatcher {
 public:
  ~DownloadWatcher() { Stop(); }

  bool running() const { return thread_.joinable(); }

  bool Start(HWND notify, UINT message) {
    if (running()) return true;
    PWSTR folder = nullptr;
    if (FAILED(::SHGetKnownFolderPath(kFolderIdDownloads, 0, nullptr,
                                      &folder)) ||
        folder == nullptr) {
      if (folder != nullptr) ::CoTaskMemFree(folder);
      return false;
    }
    dir_ = folder;
    ::CoTaskMemFree(folder);
    dir_handle_ = ::CreateFileW(
        dir_.c_str(), FILE_LIST_DIRECTORY,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
        OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED,
        nullptr);
    if (dir_handle_ == INVALID_HANDLE_VALUE) return false;
    stop_event_ = ::CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (stop_event_ == nullptr) {
      ::CloseHandle(dir_handle_);
      dir_handle_ = INVALID_HANDLE_VALUE;
      return false;
    }
    notify_ = notify;
    message_ = message;
    thread_ = std::thread([this]() { Run(); });
    return true;
  }

  void Stop() {
    if (thread_.joinable()) {
      ::SetEvent(stop_event_);
      thread_.join();
    }
    if (stop_event_ != nullptr) ::CloseHandle(stop_event_);
    stop_event_ = nullptr;
    if (dir_handle_ != INVALID_HANDLE_VALUE) ::CloseHandle(dir_handle_);
    dir_handle_ = INVALID_HANDLE_VALUE;
  }

 private:
  void Run() {
    constexpr DWORD kBufferBytes = 64 * 1024;
    std::unique_ptr<DWORD[]> buffer(new DWORD[kBufferBytes / sizeof(DWORD)]);
    OVERLAPPED ov = {};
    ov.hEvent = ::CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (ov.hEvent == nullptr) return;
    for (;;) {
      ::ResetEvent(ov.hEvent);
      if (!::ReadDirectoryChangesW(dir_handle_, buffer.get(), kBufferBytes,
                                   FALSE, FILE_NOTIFY_CHANGE_FILE_NAME,
                                   nullptr, &ov, nullptr)) {
        break;
      }
      HANDLE handles[2] = {ov.hEvent, stop_event_};
      const DWORD wait =
          ::WaitForMultipleObjects(2, handles, FALSE, INFINITE);
      DWORD bytes = 0;
      if (wait != WAIT_OBJECT_0) {
        ::CancelIoEx(dir_handle_, &ov);
        ::GetOverlappedResult(dir_handle_, &ov, &bytes, TRUE);
        break;
      }
      if (!::GetOverlappedResult(dir_handle_, &ov, &bytes, FALSE)) break;
      if (bytes == 0) continue;  // too many changes at once: skip them
      const BYTE* base = reinterpret_cast<const BYTE*>(buffer.get());
      size_t offset = 0;
      for (;;) {
        const auto* info =
            reinterpret_cast<const FILE_NOTIFY_INFORMATION*>(base + offset);
        if (info->Action == FILE_ACTION_ADDED ||
            info->Action == FILE_ACTION_RENAMED_NEW_NAME) {
          const std::wstring name(info->FileName,
                                  info->FileNameLength / sizeof(wchar_t));
          if (!name.empty() && name.find(L'\\') == std::wstring::npos &&
              !IsPartialDownloadName(name)) {
            auto* path = new std::wstring(dir_ + L"\\" + name);
            if (!::PostMessageW(notify_, message_, 0,
                                reinterpret_cast<LPARAM>(path))) {
              delete path;
            }
          }
        }
        if (info->NextEntryOffset == 0) break;
        offset += info->NextEntryOffset;
        if (offset >= bytes) break;
      }
    }
    ::CloseHandle(ov.hEvent);
  }

  std::wstring dir_;
  HANDLE dir_handle_ = INVALID_HANDLE_VALUE;
  HANDLE stop_event_ = nullptr;
  HWND notify_ = nullptr;
  UINT message_ = 0;
  std::thread thread_;
};

// ---------------------------------------------------------------------------
// Small Windows helpers.
// ---------------------------------------------------------------------------

// The executable name of the process that owns the clipboard ("" if unknown).
std::string ClipboardOwnerExe() {
  HWND owner = ::GetClipboardOwner();
  if (owner == nullptr) return "";
  DWORD pid = 0;
  ::GetWindowThreadProcessId(owner, &pid);
  if (pid == 0) return "";
  HANDLE process =
      ::OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
  if (process == nullptr) return "";
  wchar_t path[MAX_PATH * 2] = {};
  DWORD size = static_cast<DWORD>(std::size(path));
  std::string result;
  if (::QueryFullProcessImageNameW(process, 0, path, &size)) {
    result = WideToUtf8(std::wstring_view(path, size));
  }
  ::CloseHandle(process);
  return result;
}

bool IsRemotePath(const std::wstring& path) {
  if (path.size() >= 2 && path[0] == L'\\' && path[1] == L'\\') return true;
  if (path.size() >= 2 && path[1] == L':') {
    const wchar_t root[] = {path[0], L':', L'\\', L'\0'};
    return ::GetDriveTypeW(root) == DRIVE_REMOTE;
  }
  return false;
}

struct FileState {
  bool exists = false;
  bool is_directory = false;
  uint64_t size = 0;
};

FileState StatFile(const std::wstring& path) {
  FileState state;
  WIN32_FILE_ATTRIBUTE_DATA data = {};
  if (!::GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data)) {
    return state;
  }
  state.exists = true;
  state.is_directory = (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
  state.size = (static_cast<uint64_t>(data.nFileSizeHigh) << 32) |
               data.nFileSizeLow;
  return state;
}

bool FullScreenAppActive() {
  QUERY_USER_NOTIFICATION_STATE state = QUNS_ACCEPTS_NOTIFICATIONS;
  if (FAILED(::SHQueryUserNotificationState(&state))) return false;
  return state == QUNS_BUSY || state == QUNS_RUNNING_D3D_FULL_SCREEN ||
         state == QUNS_PRESENTATION_MODE;
}

uint32_t DpiOfMonitor(HMONITOR monitor) {
  using GetDpiForMonitorFn = HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*);
  static GetDpiForMonitorFn fn = []() -> GetDpiForMonitorFn {
    HMODULE shcore =
        ::LoadLibraryExW(L"shcore.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (shcore == nullptr) return nullptr;
    return reinterpret_cast<GetDpiForMonitorFn>(
        reinterpret_cast<void*>(::GetProcAddress(shcore, "GetDpiForMonitor")));
  }();
  UINT x = 96, y = 96;
  if (fn != nullptr && monitor != nullptr &&
      SUCCEEDED(fn(monitor, /*MDT_EFFECTIVE_DPI=*/0, &x, &y)) && x >= 48) {
    return x;
  }
  HDC dc = ::GetDC(nullptr);
  const int dpi = ::GetDeviceCaps(dc, LOGPIXELSX);
  ::ReleaseDC(nullptr, dc);
  return dpi > 0 ? static_cast<uint32_t>(dpi) : 96;
}

// Windows created on this thread follow the DPI of their monitor (the broker
// itself is only system-DPI aware).
void UsePerMonitorDpiOnThisThread() {
  using SetThreadDpiFn = void*(WINAPI*)(void*);
  HMODULE user32 = ::GetModuleHandleW(L"user32.dll");
  if (user32 == nullptr) return;
  auto fn = reinterpret_cast<SetThreadDpiFn>(reinterpret_cast<void*>(
      ::GetProcAddress(user32, "SetThreadDpiAwarenessContext")));
  if (fn == nullptr) return;
  // DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 is ((DPI_AWARENESS_CONTEXT)-4).
  fn(reinterpret_cast<void*>(static_cast<intptr_t>(-4)));
}

ShelfRect ToShelfRect(const RECT& r) {
  ShelfRect s;
  s.left = r.left;
  s.top = r.top;
  s.right = r.right;
  s.bottom = r.bottom;
  return s;
}

int CALLBACK FontFoundProc(const LOGFONTW*, const TEXTMETRICW*, DWORD,
                           LPARAM param) {
  *reinterpret_cast<bool*>(param) = true;
  return 0;
}

bool FontExists(const wchar_t* face) {
  HDC dc = ::GetDC(nullptr);
  LOGFONTW lf = {};
  lf.lfCharSet = DEFAULT_CHARSET;
  wcsncpy_s(lf.lfFaceName, face, _TRUNCATE);
  bool found = false;
  ::EnumFontFamiliesExW(dc, &lf, &FontFoundProc,
                        reinterpret_cast<LPARAM>(&found), 0);
  ::ReleaseDC(nullptr, dc);
  return found;
}

const wchar_t* PickFontFace() {
  static const wchar_t* const kFaces[] = {L"Noto Sans JP", L"Meiryo UI",
                                          L"Yu Gothic UI", L"Segoe UI"};
  for (const wchar_t* face : kFaces) {
    if (FontExists(face)) return face;
  }
  return L"MS UI Gothic";
}

// A box with round corners and an edge one pixel wide (|border| == |fill|:
// no edge). The corners are blended with what is under them, as GDI's own
// RoundRect leaves steps.
void DrawRound(HDC dc, const RECT& r, int radius, COLORREF fill,
               COLORREF border) {
  const RECT box = {r.left, r.top, r.right + 1, r.bottom + 1};
  const int w = box.right - box.left;
  const int h = box.bottom - box.top;
  if (w <= 0 || h <= 0) return;
  const int n = std::clamp(radius, 0, std::min(w, h) / 2);
  const auto paint = [dc](int left, int top, int right, int bottom,
                          COLORREF color) {
    if (right <= left || bottom <= top) return;
    const RECT part = {left, top, right, bottom};
    ::SetDCBrushColor(dc, color);
    ::FillRect(dc, &part, static_cast<HBRUSH>(::GetStockObject(DC_BRUSH)));
  };
  // The corners first: they need the pixels under the box.
  for (int y = 0; y < n; ++y) {
    for (int x = 0; x < n; ++x) {
      const double d = std::hypot(n - x - 0.5, n - y - 0.5);
      const double outer = std::clamp(n - d + 0.5, 0.0, 1.0);
      if (outer <= 0) continue;
      const double inner = std::clamp(n - 1 - d + 0.5, 0.0, 1.0);
      const COLORREF color = Blend(border, fill, inner / outer);
      const POINT at[] = {{box.left + x, box.top + y},
                          {box.right - 1 - x, box.top + y},
                          {box.left + x, box.bottom - 1 - y},
                          {box.right - 1 - x, box.bottom - 1 - y}};
      for (const POINT& p : at) {
        ::SetPixelV(dc, p.x, p.y,
                    outer >= 1 ? color
                               : Blend(::GetPixel(dc, p.x, p.y), color, outer));
      }
    }
  }
  paint(box.left + n, box.top, box.right - n, box.top + 1, border);
  paint(box.left + n, box.bottom - 1, box.right - n, box.bottom, border);
  paint(box.left, box.top + n, box.left + 1, box.bottom - n, border);
  paint(box.right - 1, box.top + n, box.right, box.bottom - n, border);
  paint(box.left + n, box.top + 1, box.right - n, box.top + n, fill);
  paint(box.left + n, box.bottom - n, box.right - n, box.bottom - 1, fill);
  paint(box.left + 1, box.top + n, box.right - 1, box.bottom - n, fill);
}

// A thin × of |half| pixels each way from the center of |box|.
void DrawCross(HDC dc, const RECT& box, int half, int width, COLORREF color) {
  HPEN pen = ::CreatePen(PS_SOLID, std::max(1, width), color);
  HGDIOBJ old_pen = ::SelectObject(dc, pen);
  const int cx = (box.left + box.right) / 2;
  const int cy = (box.top + box.bottom) / 2;
  const int d = half;
  ::MoveToEx(dc, cx - d, cy - d, nullptr);
  ::LineTo(dc, cx + d + 1, cy + d + 1);
  ::MoveToEx(dc, cx + d, cy - d, nullptr);
  ::LineTo(dc, cx - d - 1, cy + d + 1);
  ::SelectObject(dc, old_pen);
  ::DeleteObject(pen);
}

void DrawDot(HDC dc, int left, int top, int size, COLORREF color) {
  DrawRound(dc, RECT{left, top, left + size - 1, top + size - 1}, size / 2,
            color, color);
}

// How many characters of |text| fit into one line of |width|: Latin words are
// not cut, and a line does not start with 「。」 or 「、」.
size_t FitLine(HDC dc, const std::wstring& text, int width) {
  int fit = 0;
  SIZE size = {};
  const int length = static_cast<int>(text.size());
  if (!::GetTextExtentExPointW(dc, text.c_str(), length, width, &fit, nullptr,
                               &size) ||
      fit >= length) {
    return text.size();
  }
  size_t n = static_cast<size_t>(std::max(1, fit));
  const auto latin = [&text](size_t i) {
    return text[i] > L' ' && text[i] < 0x80;
  };
  if (n > 1 && latin(n - 1) && latin(n)) {
    const size_t space = text.rfind(L' ', n);
    if (space != std::wstring::npos && space > n / 2) n = space + 1;
  } else if (n > 1 && std::wstring_view(L"、。，．）」』】！？ー").find(text[n]) !=
                          std::wstring_view::npos) {
    --n;
  }
  return n;
}

// The grip of a card: six dots in two columns (as "⠿"), the sign that the
// card can be picked up and dragged.
void DrawGrip(HDC dc, const RECT& box, int unit, COLORREF color) {
  const int d = std::max(2, unit * 3);
  const int step = d + std::max(2, unit * 3);
  const int total_w = d + step;
  const int total_h = d + 2 * step;
  const int x0 = (box.left + box.right - total_w) / 2;
  const int y0 = (box.top + box.bottom - total_h) / 2;
  for (int col = 0; col < 2; ++col) {
    for (int row = 0; row < 3; ++row) {
      DrawDot(dc, x0 + col * step, y0 + row * step, d, color);
    }
  }
}

// A push pin (thumbtack) as on a notice board, the way "pin" buttons look:
// a flat cap, a narrow neck, a wide plate and a thin needle, tilted so that
// the needle points down to the left. |filled| draws it solid (the pin is
// on), otherwise only its outline. Drawn four times larger and scaled down,
// so that the slanted edges are smooth; |back| is the color behind it.
void DrawPushPin(HDC dc, const RECT& box, double scale, COLORREF color,
                 bool filled, COLORREF back) {
  const int bw = box.right - box.left;
  const int bh = box.bottom - box.top;
  if (bw <= 0 || bh <= 0) return;
  constexpr int kSuper = 4;
  HDC mem = ::CreateCompatibleDC(dc);
  HBITMAP bmp = ::CreateCompatibleBitmap(dc, bw * kSuper, bh * kSuper);
  if (mem == nullptr || bmp == nullptr) {
    if (bmp != nullptr) ::DeleteObject(bmp);
    if (mem != nullptr) ::DeleteDC(mem);
    return;
  }
  HGDIOBJ old_bmp = ::SelectObject(mem, bmp);
  RECT all = {0, 0, bw * kSuper, bh * kSuper};
  HBRUSH back_brush = ::CreateSolidBrush(back);
  ::FillRect(mem, &all, back_brush);
  ::DeleteObject(back_brush);

  // The pin standing up (needle down), in 96 DPI units around (0, 0).
  static constexpr double kBody[][2] = {
      {-4.5, -9.0}, {4.5, -9.0},  {4.5, -6.5}, {2.4, -6.5},
      {2.4, -2.6},  {5.6, -2.6},  {5.6, -0.6}, {-5.6, -0.6},
      {-5.6, -2.6}, {-2.4, -2.6}, {-2.4, -6.5}, {-4.5, -6.5},
  };
  const double k = scale * kSuper;
  const double cx = bw * kSuper / 2.0;
  const double cy = bh * kSuper / 2.0;
  // 40 degrees clockwise: the head up to the right, the needle down left.
  const double c = std::cos(0.698);
  const double sn = std::sin(0.698);
  const auto at = [&](double x, double y) {
    y += 0.2;  // the middle of the drawing
    return POINT{static_cast<LONG>(std::lround(cx + (x * c - y * sn) * k)),
                 static_cast<LONG>(std::lround(cy + (x * sn + y * c) * k))};
  };
  const int line = std::max(1, static_cast<int>(std::lround(1.4 * k)));
  HPEN needle = ::CreatePen(PS_SOLID, line, color);
  HGDIOBJ old_pen = ::SelectObject(mem, needle);
  const POINT n0 = at(0, -0.6);
  const POINT n1 = at(0, 8.6);
  ::MoveToEx(mem, n0.x, n0.y, nullptr);
  ::LineTo(mem, n1.x, n1.y);
  POINT pts[std::size(kBody)];
  for (size_t i = 0; i < std::size(kBody); ++i) {
    pts[i] = at(kBody[i][0], kBody[i][1]);
  }
  HBRUSH fill = ::CreateSolidBrush(filled ? color : back);
  HGDIOBJ old_brush = ::SelectObject(mem, fill);
  ::Polygon(mem, pts, static_cast<int>(std::size(kBody)));
  ::SelectObject(mem, old_brush);
  ::SelectObject(mem, old_pen);
  ::DeleteObject(fill);
  ::DeleteObject(needle);

  ::SetStretchBltMode(dc, HALFTONE);
  ::SetBrushOrgEx(dc, 0, 0, nullptr);
  ::StretchBlt(dc, box.left, box.top, bw, bh, mem, 0, 0, bw * kSuper,
               bh * kSuper, SRCCOPY);
  ::SelectObject(mem, old_bmp);
  ::DeleteObject(bmp);
  ::DeleteDC(mem);
}

int64_t NowSeconds() { return static_cast<int64_t>(::_time64(nullptr)); }

// Whether a menu is open somewhere (the menu of the 「あ」 mark is one). Menus
// are top-most as well: the shelf must not be put on top of them.
bool MenuIsOpen() {
  const HWND menu = ::FindWindowW(L"#32768", nullptr);
  return menu != nullptr && ::IsWindowVisible(menu) != FALSE;
}

// Whether any mouse button is held down now (physical buttons, so also
// for swapped buttons).
bool AnyMouseButtonDown() {
  return ((::GetAsyncKeyState(VK_LBUTTON) | ::GetAsyncKeyState(VK_RBUTTON) |
           ::GetAsyncKeyState(VK_MBUTTON)) &
          0x8000) != 0;
}

// Whether Windows wants window animations ("アニメーションを表示する").
bool AnimationsOn() {
  BOOL on = TRUE;
  if (!::SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &on, 0)) {
    return true;
  }
  return on != FALSE;
}

RECT LerpRect(const RECT& a, const RECT& b, double t) {
  const auto mix = [t](LONG x, LONG y) {
    return static_cast<LONG>(std::lround(x + (y - x) * t));
  };
  return RECT{mix(a.left, b.left), mix(a.top, b.top), mix(a.right, b.right),
              mix(a.bottom, b.bottom)};
}

// ---------------------------------------------------------------------------
// The shelf.
// ---------------------------------------------------------------------------

class CopyShelf;
CopyShelf* g_shelf = nullptr;

// kGrip: the six dots at the left of a card (click = copy, drag = drag);
// kText: the text of a text card (click = edit in place); kBody: the rest of
// a card that cannot be edited (files, pictures, long texts: click = copy);
// kPin: the push pin at the right of a card (この棚に留める: kept on the
// shelf, also after a restart; click = on / off);
// kHeader / kBackground: drag to move the shelf; kResize: an edge or corner.
enum class Part {
  kNone,
  kHeader,
  kHeaderClose,
  kBackground,
  kGrip,
  kText,
  kBody,
  kPin,
  kResize,
  // Round 16.
  kHeaderCapture,  // 「画面から取る」
  kSearch,         // the search box (the edit itself takes its own clicks)
  kSearchClear,    // the × in the search box
  kCheck,          // the round check at the left of a text card
  kBar,            // the まとめて貼る bar
  kBarPaste,       // 「まとめて貼る（N件）」
  kBarClear,       // 「選択をやめる」
  kNotice,         // a message on the shelf (a click puts it away)
  kFill,           // the 定型文 fill box
  kFillCopy,       // its 「コピー」
  kFillCancel,     // its 「やめる」
};

struct Hit {
  int slot = -1;  // index into visible_ (cards), -1 for the header / none
  Part part = Part::kNone;
  int zone = 0;  // kZone* bits for kResize
};

enum class PanelDrag { kNone, kMove, kResize };

enum class OpenReason { kCopy, kHover, kDrag, kClick, kShow };

// What the window shows for a card besides the model (icons, names, the
// "file is gone" state).
struct CardVisual {
  HICON icon = nullptr;
  HBITMAP thumb = nullptr;
  int thumb_w = 0;
  int thumb_h = 0;
  std::wstring title;
  std::wstring sub;
  bool missing = false;
  size_t existing = 0;
};

class ShelfDropTarget;

class CopyShelf {
 public:
  bool Create(bool show);
  void Destroy();

  // Drop target callbacks.
  bool CanAccept(IDataObject* data) const;
  void OnDragEnter();
  void OnDragOver();
  void OnDragLeave();
  void OnDrop(IDataObject* data);

 private:
  static LRESULT CALLBACK HostProc(HWND, UINT, WPARAM, LPARAM);
  static LRESULT CALLBACK HandleProc(HWND, UINT, WPARAM, LPARAM);
  static LRESULT CALLBACK PanelProc(HWND, UINT, WPARAM, LPARAM);
  static LRESULT CALLBACK EditProc(HWND, UINT, WPARAM, LPARAM);
  static LRESULT CALLBACK OverlayProc(HWND, UINT, WPARAM, LPARAM);
  LRESULT OnHost(UINT msg, WPARAM wp, LPARAM lp);
  LRESULT OnHandle(UINT msg, WPARAM wp, LPARAM lp);
  LRESULT OnPanel(UINT msg, WPARAM wp, LPARAM lp);
  LRESULT OnEdit(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
  LRESULT OnOverlay(UINT msg, WPARAM wp, LPARAM lp);

  // Settings.
  void RefreshSettings();
  void ApplyEnabled(bool enabled);
  void SaveEnabled(bool enabled);
  void SaveStayClosed(bool stay_closed);
  void SaveClickOnly(bool click_only);
  // Writes one field of the settings through the converter (as the settings
  // dialog does), else into the file.
  void SaveSettingField(void (*set)(config::Config*, bool), bool value);
  void LoadPlace();
  void SavePlace();

  // Clipboard.
  void OnClipboardUpdate();
  bool FocusLooksLikePassword() const;
  bool PutOnClipboard(const std::vector<ClipItem>& items);

  // Cards.
  void AfterModelChange();
  void BuildVisual(const ShelfCard& card, CardVisual* visual) const;
  void RefreshVisuals();
  void ForgetVisual(uint64_t id);
  void TogglePin(uint64_t id);
  // The pinned cards on disk (copy_shelf_pins.txt and its pictures): put
  // back when the shelf is switched on (and the old copy_pins.tsv moved
  // onto the shelf once), saved after every change of a pinned card.
  void LoadPinnedCards();
  void MigrateOldPins();
  // Saves when the model reports a change (or always with |force|).
  // Returns false when the file could not be written.
  bool SavePins(bool force);
  void RemoveCard(uint64_t id);
  void ActivateCard(uint64_t id);
  void StartDrag(uint64_t id);
  std::vector<std::wstring> ExistingPaths(const ShelfCard& card) const;
  void Flash(uint64_t id, const wchar_t* text, bool ok);

  // In-place edit of a text card.
  static bool CanEdit(const ShelfCard& card);
  void StartEdit(uint64_t id, const POINT* click);
  // Ends the edit (saving the text when |save|). |relayout| false: the
  // caller lays the windows out itself.
  void EndEdit(bool save, bool relayout = true);
  void ApplyEdit(uint64_t id, const std::wstring& edited);
  void PositionEdit();

  // Downloads.
  void ApplyDownloads(bool on);
  void OnDownloadFile(std::wstring path);
  void CheckDownloads();

  // Showing.
  void OpenPanel(OpenReason reason);
  void ClosePanel();
  void CloseFromButton();
  void Layout();
  void OnTick();
  // States that keep the shelf from going back into the handle but may be
  // left over when Windows did not send their end (a lost mouse capture, a
  // drag that ended elsewhere, an edit box without the keyboard).
  void ClearLeftovers(uint64_t now, bool over);
  void OnWatch();
  void UpdateTickTimer();
  void StartFade();
  void OnFade();
  bool CursorOverShelf() const;
  bool PanelWanted() const { return open_ || place_.open_pinned; }
  HMONITOR MonitorForPlace(ShelfRect* work) const;
  ShelfPlace EffectivePlace(const ShelfRect& work) const;
  void MoveHandleTo(POINT cursor);
  void FinishMove();

  // Moving and resizing the shelf with the mouse.
  void BeginPanelDrag(PanelDrag kind, int zone);
  void UpdatePanelDrag();
  void EndPanelDrag();
  void SetPanelRegion(int width, int height, int radius);

  // Opening / closing animation (grows out of / shrinks into the handle).
  void StartPanelAnim(bool opening, const RECT& from, const RECT& to);
  void ApplyAnimFrame(const RECT& r, int alpha);
  void OnAnim();
  void StopPanelAnim(bool finished);

  // Geometry of the panel (client coordinates).
  double Scale() const { return dpi_ / 96.0; }
  int S(int v) const { return static_cast<int>(v * Scale() + 0.5); }
  // Pixels back to 96 DPI units (the saved size of the shelf).
  int Unscale(int px) const { return static_cast<int>(px / Scale() + 0.5); }
  int PanelWidth() const { return panel_rect_.right - panel_rect_.left; }
  int PanelHeight() const { return panel_rect_.bottom - panel_rect_.top; }
  RECT HeaderRect() const;
  RECT HeaderCloseRect() const;
  RECT BodyRect() const;
  RECT SlotRect(int slot) const;
  RECT GripRect(int slot) const;
  // The push pin at the right of a card.
  RECT PinRect(int slot) const;
  RECT TextRect(int slot, int lines) const;
  RECT EditRect(int slot) const;
  void DrawCheck(HDC dc, int slot, const ShelfCard& card);
  void ReadLook();
  int MaxScroll() const;
  void SetScroll(int value);
  int ResizeZoneAt(POINT pt) const;
  Hit HitTest(POINT pt) const;
  const ShelfCard* CardAtSlot(int slot) const;
  int SlotOfId(uint64_t id) const;

  // Painting.
  void MakeFonts();
  void PaintPanel(HDC dc);
  void DrawPanelContent(HDC dc, int width, int height);
  HBITMAP RenderPanelBitmap(int width, int height);
  void PaintHandle(HDC dc);
  void DrawHeader(HDC dc);
  void DrawHint(HDC dc);
  void DrawCard(HDC dc, int slot);

  // Tray and menus.
  void AddTrayIcon();
  void RemoveTrayIcon();
  HICON MakeTrayIcon() const;
  UINT TrackMenu(HMENU menu);
  void ShowMenu(bool from_tray);
  void ShowCardMenu(uint64_t id);

  // The small tooltip over a push pin (what it does).
  void CreateTip();
  void UpdateTip();
  void HideTip();
  void RelayToTip(UINT msg, WPARAM wp, LPARAM lp);
  void OpenSettings();

  // --- Round 16 -------------------------------------------------------------
  // Subclasses one of the shelf's EDIT boxes (in-place edit, search, fill).
  void SubclassEdit(HWND edit);
  // The window to give the keyboard back to when the shelf lets it go.
  HWND ForegroundToReturnTo() const;
  // The shelf takes the keyboard (search box, fill box) / gives it back.
  void TakeKeyboard();
  void ReleaseKeyboard(bool give_back);
  bool HasKeyboardChild() const;

  // Search box.
  bool SearchShown() const { return search_on_ && search_edit_ != nullptr; }
  bool BarShown() const { return multi_paste_on_ && !selected_.empty(); }
  // The search edit box over its place (hidden while the shelf moves).
  void PositionSearch();
  RECT SearchRect() const;
  RECT SearchEditRect() const;
  RECT SearchClearRect() const;
  void OnSearchChanged();
  void ClearSearch();
  void DrawSearch(HDC dc);

  // 「画面から取る」.
  RECT HeaderCaptureRect() const;
  void StartScreenCapture();
  void FinishScreenCapture(const RECT& area);
  void CancelScreenCapture();
  void EndScreenCapture();
  void PaintOverlay(HDC dc, const RECT& paint);
  RECT OverlaySelection() const;
  void OnOcrDone(OcrDone* done);
  // Reads the text in the picture cards (one at a time, for the search box).
  void QueueImageTexts();

  // Messages on the shelf (above the cards).
  void ShowNotice(const std::wstring& text, uint64_t ms);
  int MeasureNotice(int width) const;
  RECT NoticeRect() const;

  // まとめて貼る.
  bool Selectable(const ShelfCard& card) const;
  bool IsSelected(uint64_t id) const;
  void ToggleSelect(uint64_t id);
  void SelectRange(uint64_t id);
  void ClearSelection();
  void PasteSelected();
  void UpdateEscHotKey();
  RECT CheckRect(int slot) const;
  RECT BarRect() const;
  RECT BarPasteRect() const;
  RECT BarClearRect() const;
  void DrawBar(HDC dc);

  // 定型文.
  bool NeedsFill(const ShelfCard& card) const;
  void ToggleTemplate(uint64_t id);
  void OpenFill(uint64_t id);
  void CloseFill(bool give_back);
  void CopyFill();
  void PositionFill();
  int FillHeight() const;
  RECT FillCopyRect() const;
  RECT FillCancelRect() const;
  RECT FillFieldRect(size_t index) const;
  void DrawFill(HDC dc);

  HWND host_ = nullptr;
  HWND handle_ = nullptr;
  HWND panel_ = nullptr;
  HWND tip_ = nullptr;
  uint64_t tip_id_ = 0;
  Part tip_part_ = Part::kNone;
  std::wstring tip_text_;
  RECT tip_rect_ = {0, 0, 0, 0};
  ShelfDropTarget* drop_target_ = nullptr;
  bool drop_registered_handle_ = false;
  bool drop_registered_panel_ = false;

  // Settings.
  bool enabled_ = true;
  uint32_t seconds_ = 30;
  bool downloads_ = false;
  std::string exclude_apps_;
  // Round 16 switches (settings dialog, all on by default).
  bool search_on_ = true;
  bool screen_text_on_ = true;
  bool multi_paste_on_ = true;
  bool templates_on_ = true;

  bool listening_ = false;
  bool tray_added_ = false;
  int read_retries_ = 0;
  DWORD ignore_seq_ = 0;
  UINT taskbar_created_msg_ = 0;
  UINT show_msg_ = 0;
  UINT reload_msg_ = 0;
  UINT fmt_exclude_ = 0;
  UINT fmt_can_include_ = 0;
  UINT fmt_can_upload_ = 0;

  // State of the windows.
  ShelfPlace place_;
  Edge edge_ = Edge::kBottom;
  bool open_ = false;
  OpenReason open_reason_ = OpenReason::kHover;
  uint64_t retract_at_ = 0;  // 0: no automatic retract
  bool hidden_for_fullscreen_ = false;
  // "青いボタンをしばらく隠す": the handle (and the shelf) hidden until the
  // next copy or until the shelf is opened on purpose (OpenReason::kShow).
  // Not saved.
  bool hidden_by_user_ = false;
  bool HandleHidden() const {
    return hidden_for_fullscreen_ || hidden_by_user_ || capture_;
  }
  void HideHandleForNow();
  // "コピーしたときに棚を開かない" (run_with_you_copy_shelf_stay_closed).
  bool stay_closed_ = false;
  // "マウスが触れただけでは棚を開かない" (run_with_you_copy_shelf_click_only).
  bool click_only_ = false;
  bool in_drag_ = false;     // a card is being dragged out
  bool drag_over_ = false;   // something is being dragged over the shelf
  uint64_t drag_seen_ms_ = 0;  // the last DragEnter / DragOver
  // Ticks in a row in which a press, a drag of the shelf or an edit looked
  // left over (no mouse button down, no keyboard focus): cleared after two.
  int stale_ticks_ = 0;
  bool menu_open_ = false;
  bool handle_hover_ = false;
  bool handle_tracking_ = false;
  bool handle_down_ = false;
  bool moving_ = false;
  POINT handle_down_pt_ = {0, 0};
  ShelfPlace move_place_;
  uint64_t glow_until_ = 0;
  uint32_t dpi_ = 96;
  RECT handle_rect_ = {0, 0, 0, 0};
  RECT panel_rect_ = {0, 0, 0, 0};
  int panel_alpha_ = 0;
  int panel_alpha_target_ = 0;
  bool panel_hiding_ = false;
  int handle_alpha_ = 0;
  int handle_alpha_target_ = 0;

  // Cards on screen, in drawing order (top to bottom): ids.
  std::vector<uint64_t> visible_;
  uint64_t hover_id_ = 0;
  Part hover_part_ = Part::kNone;
  bool panel_tracking_ = false;
  uint64_t down_id_ = 0;
  Part down_part_ = Part::kNone;
  POINT down_pt_ = {0, 0};
  uint64_t flash_id_ = 0;
  std::wstring flash_text_;
  bool flash_ok_ = true;

  // Moving / resizing the shelf.
  PanelDrag panel_drag_ = PanelDrag::kNone;
  bool panel_drag_started_ = false;
  int resize_zone_ = 0;
  POINT panel_drag_pt_ = {0, 0};
  RECT panel_drag_rect_ = {0, 0, 0, 0};
  int region_w_ = 0;
  int region_h_ = 0;
  // Scrolling when the cards do not fit (pixels from the top).
  int scroll_ = 0;
  uint64_t last_newest_id_ = 0;

  // The last SavePins failed: the next one writes even without a change.
  bool pins_unsaved_ = false;

  // In-place edit.
  HWND edit_ = nullptr;
  uint64_t edit_id_ = 0;
  LPARAM edit_serial_ = 0;
  HWND edit_prev_foreground_ = nullptr;
  HBRUSH edit_brush_ = nullptr;
  Look look_ = kLightLook;
  int line_h_ = 17;  // of font_

  // Opening / closing animation.
  bool anim_ = false;
  bool anim_opening_ = false;
  uint64_t anim_start_ = 0;
  RECT anim_from_ = {0, 0, 0, 0};
  RECT anim_to_ = {0, 0, 0, 0};
  RECT anim_rect_ = {0, 0, 0, 0};
  int anim_alpha_from_ = 0;
  int anim_alpha_to_ = 0;
  HBITMAP anim_bitmap_ = nullptr;  // the shelf drawn at its full size
  int anim_bitmap_w_ = 0;
  int anim_bitmap_h_ = 0;

  ShelfModel model_;
  std::map<uint64_t, CardVisual> visuals_;
  std::vector<PendingDownload> pending_downloads_;
  DownloadWatcher watcher_;

  HFONT font_ = nullptr;
  HFONT font_bold_ = nullptr;
  HFONT font_small_ = nullptr;
  HFONT font_count_ = nullptr;

  // --- Round 16 -------------------------------------------------------------
  WNDPROC edit_class_proc_ = nullptr;  // the EDIT class's own procedure
  // The app that had the keyboard before the search box / fill box took it.
  HWND kb_prev_foreground_ = nullptr;

  // Search box.
  HWND search_edit_ = nullptr;
  std::wstring search_query_;
  bool search_focused_ = false;

  // 「画面から取る」.
  bool capture_ = false;          // the overlay is up (the shelf is hidden)
  bool capture_reading_ = false;  // its area is being read
  HWND overlay_ = nullptr;
  HBITMAP capture_bitmap_ = nullptr;  // the whole screen, 32-bit top-down
  void* capture_bits_ = nullptr;
  int capture_w_ = 0;
  int capture_h_ = 0;
  POINT capture_origin_ = {0, 0};  // the virtual screen's top left
  RECT capture_label_ = {0, 0, 0, 0};
  bool selecting_ = false;
  POINT sel_from_ = {0, 0};
  POINT sel_to_ = {0, 0};
  OcrQueue ocr_;
  uint64_t ocr_image_id_ = 0;  // the picture being read now
  std::vector<uint64_t> ocr_tried_;  // pictures not read again this time

  // Message on the shelf.
  std::wstring notice_text_;
  int notice_h_ = 0;

  // まとめて貼る: the chosen text cards, in the order they were chosen.
  std::vector<uint64_t> selected_;
  uint64_t select_anchor_ = 0;
  bool esc_hotkey_ = false;

  // 定型文 fill box.
  uint64_t fill_id_ = 0;
  std::vector<std::wstring> fill_names_;
  std::vector<HWND> fill_edits_;
  RECT fill_rect_ = {0, 0, 0, 0};
};

class ShelfDropTarget : public IDropTarget {
 public:
  explicit ShelfDropTarget(CopyShelf* shelf) : shelf_(shelf) {}

  STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
    if (ppv == nullptr) return E_POINTER;
    if (IsEqualIID(riid, __uuidof(IUnknown)) ||
        IsEqualIID(riid, __uuidof(IDropTarget))) {
      *ppv = static_cast<IDropTarget*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  STDMETHODIMP_(ULONG) AddRef() override { return ++refs_; }
  STDMETHODIMP_(ULONG) Release() override {
    const ULONG r = --refs_;
    if (r == 0) delete this;
    return r;
  }

  STDMETHODIMP DragEnter(IDataObject* data, DWORD, POINTL,
                         DWORD* effect) override {
    accept_ = shelf_ != nullptr && shelf_->CanAccept(data);
    if (effect != nullptr) *effect = accept_ ? Choose(*effect) : DROPEFFECT_NONE;
    if (shelf_ != nullptr) shelf_->OnDragEnter();
    return S_OK;
  }
  STDMETHODIMP DragOver(DWORD, POINTL, DWORD* effect) override {
    if (effect != nullptr) *effect = accept_ ? Choose(*effect) : DROPEFFECT_NONE;
    if (shelf_ != nullptr) shelf_->OnDragOver();
    return S_OK;
  }
  STDMETHODIMP DragLeave() override {
    if (shelf_ != nullptr) shelf_->OnDragLeave();
    return S_OK;
  }
  STDMETHODIMP Drop(IDataObject* data, DWORD, POINTL, DWORD* effect) override {
    const bool accept = accept_ && shelf_ != nullptr;
    if (effect != nullptr) *effect = accept ? Choose(*effect) : DROPEFFECT_NONE;
    if (accept) shelf_->OnDrop(data);
    if (shelf_ != nullptr) shelf_->OnDragLeave();
    accept_ = false;
    return S_OK;
  }

  void Detach() { shelf_ = nullptr; }

 private:
  virtual ~ShelfDropTarget() = default;
  // The shelf only remembers where the files are: never ask the source to
  // move (that would delete the original).
  static DWORD Choose(DWORD allowed) {
    if (allowed & DROPEFFECT_COPY) return DROPEFFECT_COPY;
    if (allowed & DROPEFFECT_LINK) return DROPEFFECT_LINK;
    return DROPEFFECT_NONE;
  }
  ULONG refs_ = 1;
  CopyShelf* shelf_;
  bool accept_ = false;
};

// --- Creation ---------------------------------------------------------------

void CopyShelf::MakeFonts() {
  for (HFONT* f : {&font_, &font_bold_, &font_small_, &font_count_}) {
    if (*f != nullptr) ::DeleteObject(*f);
    *f = nullptr;
  }
  static const wchar_t* face = PickFontFace();
  const auto make = [&](int px, int weight) {
    return ::CreateFontW(-S(px), 0, 0, 0, weight, FALSE, FALSE, FALSE,
                         DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                         CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                         DEFAULT_PITCH | FF_DONTCARE, face);
  };
  font_ = make(13, FW_NORMAL);
  font_bold_ = make(12, FW_BOLD);
  font_small_ = make(11, FW_NORMAL);
  font_count_ = make(10, FW_BOLD);
  HDC dc = ::GetDC(nullptr);
  HGDIOBJ old = ::SelectObject(dc, font_);
  TEXTMETRICW tm = {};
  if (::GetTextMetricsW(dc, &tm)) line_h_ = tm.tmHeight;
  ::SelectObject(dc, old);
  ::ReleaseDC(nullptr, dc);
}

// Light or dark, as Windows is set.
void CopyShelf::ReadLook() {
  look_ = DarkApps() ? kDarkLook : kLightLook;
  if (edit_brush_ != nullptr) ::DeleteObject(edit_brush_);
  edit_brush_ = ::CreateSolidBrush(look_.card);
}

bool CopyShelf::Create(bool show) {
  DeleteDragFiles(DragFolderPath(), 0);  // left by a shelf that was killed
  const HINSTANCE inst = ::GetModuleHandleW(nullptr);
  const auto register_class = [inst](const wchar_t* name, WNDPROC proc) {
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.hInstance = inst;
    wc.lpfnWndProc = proc;
    wc.lpszClassName = name;
    wc.hCursor = ::LoadCursorW(nullptr, IDC_ARROW);
    ::RegisterClassExW(&wc);
  };
  register_class(kHostWindowClass, &CopyShelf::HostProc);
  register_class(kHandleClass, &CopyShelf::HandleProc);
  register_class(kPanelClass, &CopyShelf::PanelProc);
  {
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.hInstance = inst;
    wc.lpfnWndProc = &CopyShelf::OverlayProc;
    wc.lpszClassName = kOverlayClass;
    wc.hCursor = ::LoadCursorW(nullptr, IDC_CROSS);
    ::RegisterClassExW(&wc);
  }

  fmt_exclude_ = ::RegisterClipboardFormatW(
      L"ExcludeClipboardContentFromMonitorProcessing");
  fmt_can_include_ =
      ::RegisterClipboardFormatW(L"CanIncludeInClipboardHistory");
  fmt_can_upload_ = ::RegisterClipboardFormatW(L"CanUploadToCloudClipboard");
  taskbar_created_msg_ = ::RegisterWindowMessageW(L"TaskbarCreated");
  show_msg_ = ::RegisterWindowMessageW(kShowMessageName);
  reload_msg_ = ::RegisterWindowMessageW(kReloadMessageName);

  // A hidden top-level window (not message-only, so that the tray icon, the
  // "TaskbarCreated" broadcast, display changes and FindWindow work).
  host_ = ::CreateWindowExW(WS_EX_TOOLWINDOW, kHostWindowClass, kShelfTitle,
                            WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, inst,
                            nullptr);
  if (host_ == nullptr) return false;
  const DWORD ex = WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW |
                   WS_EX_LAYERED;
  handle_ = ::CreateWindowExW(ex, kHandleClass, kShelfTitle, WS_POPUP, 0, 0,
                              0, 0, nullptr, nullptr, inst, nullptr);
  // WS_CLIPCHILDREN: the in-place edit box is a child of the shelf.
  panel_ = ::CreateWindowExW(ex, kPanelClass, kShelfTitle,
                             WS_POPUP | WS_CLIPCHILDREN, 0, 0, 0, 0, nullptr,
                             nullptr, inst, nullptr);
  if (handle_ == nullptr || panel_ == nullptr) return false;
  ReadLook();
  CreateTip();
  // The search box (round 16): always there while the setting is on.
  search_edit_ = ::CreateWindowExW(0, L"EDIT", L"",
                                   WS_CHILD | ES_AUTOHSCROLL | ES_LEFT, 0, 0,
                                   0, 0, panel_, nullptr, inst, nullptr);
  if (search_edit_ != nullptr) {
    ::SendMessageW(search_edit_, EM_SETLIMITTEXT, 200, 0);
    SubclassEdit(search_edit_);
  }
  ocr_.SetTarget(host_, kOcrMessage);
  ::SetLayeredWindowAttributes(handle_, 0, 0, LWA_ALPHA);
  ::SetLayeredWindowAttributes(panel_, 0, 0, LWA_ALPHA);

  drop_target_ = new ShelfDropTarget(this);
  drop_registered_handle_ = SUCCEEDED(::RegisterDragDrop(handle_, drop_target_));
  drop_registered_panel_ = SUCCEEDED(::RegisterDragDrop(panel_, drop_target_));

  LoadPlace();
  enabled_ = false;  // RefreshSettings() switches everything on.
  RefreshSettings();
  AddTrayIcon();
  ::SetTimer(host_, kTimerWatch, 2000, nullptr);
  Layout();
  if (show) OpenPanel(OpenReason::kShow);
  return true;
}

void CopyShelf::Destroy() {
  EndEdit(false, /*relayout=*/false);
  CloseFill(false);
  if (overlay_ != nullptr) EndScreenCapture();
  ocr_.Stop();
  DeleteDragFiles(DragFolderPath(), 0);
  if (esc_hotkey_ && host_ != nullptr) ::UnregisterHotKey(host_, kHotKeyEsc);
  esc_hotkey_ = false;
  StopPanelAnim(false);
  watcher_.Stop();
  RemoveTrayIcon();
  if (listening_ && host_ != nullptr) {
    ::RemoveClipboardFormatListener(host_);
    listening_ = false;
  }
  if (drop_registered_handle_) ::RevokeDragDrop(handle_);
  if (drop_registered_panel_) ::RevokeDragDrop(panel_);
  drop_registered_handle_ = drop_registered_panel_ = false;
  if (drop_target_ != nullptr) {
    drop_target_->Detach();
    drop_target_->Release();
    drop_target_ = nullptr;
  }
  for (HWND* w : {&search_edit_, &tip_, &panel_, &handle_, &host_}) {
    if (*w != nullptr) ::DestroyWindow(*w);
    *w = nullptr;
  }
  while (!visuals_.empty()) ForgetVisual(visuals_.begin()->first);
  for (HFONT* f : {&font_, &font_bold_, &font_small_, &font_count_}) {
    if (*f != nullptr) ::DeleteObject(*f);
    *f = nullptr;
  }
  if (edit_brush_ != nullptr) ::DeleteObject(edit_brush_);
  edit_brush_ = nullptr;
}

LRESULT CALLBACK CopyShelf::HostProc(HWND hwnd, UINT msg, WPARAM wp,
                                     LPARAM lp) {
  if (g_shelf != nullptr && g_shelf->host_ == hwnd) {
    return g_shelf->OnHost(msg, wp, lp);
  }
  return ::DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT CALLBACK CopyShelf::HandleProc(HWND hwnd, UINT msg, WPARAM wp,
                                       LPARAM lp) {
  if (g_shelf != nullptr && g_shelf->handle_ == hwnd) {
    return g_shelf->OnHandle(msg, wp, lp);
  }
  if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
  return ::DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT CALLBACK CopyShelf::PanelProc(HWND hwnd, UINT msg, WPARAM wp,
                                      LPARAM lp) {
  if (g_shelf != nullptr && g_shelf->panel_ == hwnd) {
    return g_shelf->OnPanel(msg, wp, lp);
  }
  if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
  return ::DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT CALLBACK CopyShelf::EditProc(HWND hwnd, UINT msg, WPARAM wp,
                                     LPARAM lp) {
  if (g_shelf != nullptr && g_shelf->edit_class_proc_ != nullptr) {
    return g_shelf->OnEdit(hwnd, msg, wp, lp);
  }
  return ::DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT CALLBACK CopyShelf::OverlayProc(HWND hwnd, UINT msg, WPARAM wp,
                                        LPARAM lp) {
  if (g_shelf != nullptr && g_shelf->overlay_ == hwnd) {
    return g_shelf->OnOverlay(msg, wp, lp);
  }
  return ::DefWindowProcW(hwnd, msg, wp, lp);
}

// --- Settings -----------------------------------------------------------------

void CopyShelf::RefreshSettings() {
  config::ConfigHandler::Reload();
  const auto config = config::ConfigHandler::GetSharedConfig();
  uint32_t seconds = config->run_with_you_copy_shelf_seconds();
  if (seconds != 0) seconds = std::clamp<uint32_t>(seconds, 5, 3600);
  seconds_ = seconds;
  exclude_apps_ = config->run_with_you_typing_history_exclude_apps();
  downloads_ = config->run_with_you_copy_shelf_downloads();
  stay_closed_ = config->run_with_you_copy_shelf_stay_closed();
  click_only_ = config->run_with_you_copy_shelf_click_only();
  search_on_ = config->run_with_you_copy_shelf_search();
  screen_text_on_ = config->run_with_you_copy_shelf_screen_text();
  multi_paste_on_ = config->run_with_you_copy_shelf_multi_paste();
  templates_on_ = config->run_with_you_copy_shelf_templates();
  if (!search_on_ && !search_query_.empty()) ClearSearch();
  if (!multi_paste_on_ && !selected_.empty()) ClearSelection();
  if (!templates_on_ && fill_id_ != 0) CloseFill(false);
  const bool enabled = config->run_with_you_copy_shelf();
  if (enabled != enabled_) ApplyEnabled(enabled);
  ApplyDownloads(enabled_ && downloads_);
}

void CopyShelf::ApplyEnabled(bool enabled) {
  enabled_ = enabled;
  if (enabled) {
    if (!listening_) listening_ = ::AddClipboardFormatListener(host_) != FALSE;
    LoadPinnedCards();
    AfterModelChange();
  } else {
    if (listening_) {
      ::RemoveClipboardFormatListener(host_);
      listening_ = false;
    }
    ApplyDownloads(false);
    DeleteDragFiles(DragFolderPath(), 0);
    hidden_by_user_ = false;  // switched off: the temporary hide ends too
    // Out of RAM only: the pinned cards stay saved and come back when the
    // shelf is switched on again.
    model_.Clear();
    AfterModelChange();
  }
  Layout();
}

void CopyShelf::SaveEnabled(bool enabled) {
  SaveSettingField(
      [](config::Config* c, bool v) { c->set_run_with_you_copy_shelf(v); },
      enabled);
}

void CopyShelf::SaveStayClosed(bool stay_closed) {
  SaveSettingField(
      [](config::Config* c, bool v) {
        c->set_run_with_you_copy_shelf_stay_closed(v);
      },
      stay_closed);
}

void CopyShelf::SaveClickOnly(bool click_only) {
  SaveSettingField(
      [](config::Config* c, bool v) {
        c->set_run_with_you_copy_shelf_click_only(v);
      },
      click_only);
}

void CopyShelf::SaveSettingField(void (*set)(config::Config*, bool),
                                 bool value) {
  // Through the converter, as the settings dialog does, so that its copy of
  // the settings stays right. Only this one field changes.
  std::unique_ptr<client::ClientInterface> client =
      client::ClientFactory::NewClient();
  client->set_suppress_error_dialog(true);
  config::Config config;
  if (client->CheckVersionOrRestartServer() && client->GetConfig(&config)) {
    const config::Config before = config;
    set(&config, value);
    config::Config committed;
    const auto result = client->CompareAndSetConfig(before, config, &committed);
    if (result == commands::Output::CONFIG_UPDATE_SUCCESS ||
        result == commands::Output::CONFIG_UPDATE_UNKNOWN) {
      return;
    }
  }
  // No converter: write the file (read again right before, one field only).
  config::ConfigHandler::Reload();
  config::Config local = config::ConfigHandler::GetCopiedConfig();
  set(&local, value);
  config::ConfigHandler::SetConfig(local);
}

void CopyShelf::LoadPlace() {
  const auto text = FileUtil::GetContents(ProfilePath(kPlaceFile));
  place_ = text.ok() ? ParsePlace(*text) : ShelfPlace();
}

void CopyShelf::SavePlace() {
  WriteFileAtomically(ProfilePath(kPlaceFile), SerializePlace(place_));
}

// --- Clipboard ------------------------------------------------------------------

bool CopyShelf::FocusLooksLikePassword() const {
  const HWND fg = ::GetForegroundWindow();
  if (fg == nullptr) return false;
  const DWORD tid = ::GetWindowThreadProcessId(fg, nullptr);
  GUITHREADINFO gi = {};
  gi.cbSize = sizeof(gi);
  if (!::GetGUIThreadInfo(tid, &gi) || gi.hwndFocus == nullptr) return false;
  wchar_t cls[32] = {};
  ::GetClassNameW(gi.hwndFocus, cls, 32);
  if (_wcsicmp(cls, L"Edit") != 0) return false;
  return (::GetWindowLongPtrW(gi.hwndFocus, GWL_STYLE) & ES_PASSWORD) != 0;
}

void CopyShelf::OnClipboardUpdate() {
  ::KillTimer(host_, kTimerRetry);
  if (::GetClipboardSequenceNumber() == ignore_seq_) return;  // our own copy
  RefreshSettings();
  if (!enabled_) return;
  // Copies from the apps of the モジレコ "記録しないアプリ" list are not shown.
  if (!exclude_apps_.empty() &&
      IsAppExcluded(ClipboardOwnerExe(), exclude_apps_)) {
    return;
  }
  if (!::OpenClipboard(host_)) {
    if (++read_retries_ <= kMaxReadRetries) {
      ::SetTimer(host_, kTimerRetry, 40, nullptr);
    }
    return;
  }
  read_retries_ = 0;

  ClipboardPrivacyMarks marks;
  const auto read_dword = [](UINT format, uint32_t* value) {
    HANDLE h = ::GetClipboardData(format);
    if (h == nullptr || ::GlobalSize(h) < sizeof(DWORD)) return;
    const void* p = ::GlobalLock(h);
    if (p == nullptr) return;
    DWORD v = 0;
    std::memcpy(&v, p, sizeof(v));
    ::GlobalUnlock(h);
    *value = v;
  };
  if (fmt_exclude_ != 0 && ::IsClipboardFormatAvailable(fmt_exclude_)) {
    marks.has_exclude_from_monitor = true;
  }
  if (fmt_can_include_ != 0 && ::IsClipboardFormatAvailable(fmt_can_include_)) {
    marks.has_can_include_in_history = true;
    read_dword(fmt_can_include_, &marks.can_include_in_history);
  }
  if (fmt_can_upload_ != 0 && ::IsClipboardFormatAvailable(fmt_can_upload_)) {
    marks.has_can_upload_to_cloud = true;
    read_dword(fmt_can_upload_, &marks.can_upload_to_cloud);
  }
  if (ShouldSkipClipboard(marks)) {
    ::CloseClipboard();
    return;
  }

  std::vector<std::wstring> paths;
  std::wstring text;
  Bytes dib;
  DibInfo dib_info;
  if (::IsClipboardFormatAvailable(CF_HDROP)) {
    // Files copied in Explorer. A cut (Ctrl+X, "move") is not shown: the
    // file will be somewhere else after it is pasted.
    uint32_t effect = DROPEFFECT_COPY;
    const UINT pref = PreferredDropEffectFormat();
    if (pref != 0 && ::IsClipboardFormatAvailable(pref)) {
      read_dword(pref, &effect);
    }
    if (!(effect & DROPEFFECT_MOVE) || (effect & DROPEFFECT_COPY)) {
      paths = PathsFromHDrop(static_cast<HDROP>(::GetClipboardData(CF_HDROP)));
    }
  } else if (::IsClipboardFormatAvailable(CF_UNICODETEXT)) {
    HANDLE h = ::GetClipboardData(CF_UNICODETEXT);
    if (h != nullptr) {
      const SIZE_T bytes = ::GlobalSize(h);
      const wchar_t* p = static_cast<const wchar_t*>(::GlobalLock(h));
      if (p != nullptr) {
        const size_t max_chars = bytes / sizeof(wchar_t);
        size_t n = 0;
        while (n < max_chars && p[n] != L'\0') ++n;
        if (n <= ShelfModel::kMaxKeptChars) text.assign(p, n);
        ::GlobalUnlock(h);
      }
    }
  } else if (::IsClipboardFormatAvailable(CF_DIB)) {
    if (ReadHGlobal(::GetClipboardData(CF_DIB), &dib,
                    ShelfModel::kMaxImageBytes) &&
        !ParseDibHeader(dib, &dib_info)) {
      dib.clear();
    }
  }
  ::CloseClipboard();

  const uint64_t now = ::GetTickCount64();
  const int64_t when = NowSeconds();
  uint64_t id = 0;
  if (!paths.empty()) {
    id = model_.AddFiles(paths, now, /*from_download=*/false, when);
  } else if (!text.empty()) {
    if (FocusLooksLikePassword()) return;
    id = model_.AddText(text, now, when);
  } else if (!dib.empty()) {
    id = model_.AddImage(std::move(dib), dib_info.width, dib_info.height, now,
                         when);
  }
  if (id == 0) return;
  // A copy brings back a handle hidden with "青いボタンをしばらく隠す".
  hidden_by_user_ = false;
  // The new card is shown on top, also when a search hid it.
  if (!search_focused_ && !search_query_.empty()) ClearSearch();
  AfterModelChange();
  if (stay_closed_) {
    // "コピーしたときに棚を開かない": only the handle's count goes up and
    // glows (as for a download); an open shelf stays open.
    glow_until_ = now + kGlowMs;
    UpdateTickTimer();
    StartFade();
    return;
  }
  OpenPanel(OpenReason::kCopy);
}

bool CopyShelf::PutOnClipboard(const std::vector<ClipItem>& items) {
  bool opened = false;
  for (int i = 0; i < 5 && !opened; ++i) {
    opened = ::OpenClipboard(host_) != FALSE;
    if (!opened) ::Sleep(15);
  }
  if (!opened) return false;
  ::EmptyClipboard();
  bool ok = true;
  for (const ClipItem& item : items) {
    HGLOBAL mem = ToHGlobal(item.bytes);
    if (mem == nullptr) {
      ok = false;
      continue;
    }
    if (::SetClipboardData(item.format, mem) == nullptr) {
      ::GlobalFree(mem);
      ok = false;
    }
  }
  ::CloseClipboard();
  ignore_seq_ = ::GetClipboardSequenceNumber();
  return ok;
}

// --- Cards ----------------------------------------------------------------------

void CopyShelf::ForgetVisual(uint64_t id) {
  auto it = visuals_.find(id);
  if (it == visuals_.end()) return;
  if (it->second.icon != nullptr) ::DestroyIcon(it->second.icon);
  if (it->second.thumb != nullptr) ::DeleteObject(it->second.thumb);
  visuals_.erase(it);
}

std::vector<std::wstring> CopyShelf::ExistingPaths(
    const ShelfCard& card) const {
  std::vector<std::wstring> out;
  for (const std::wstring& p : card.paths) {
    if (::GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES) {
      out.push_back(p);
    }
  }
  return out;
}

void CopyShelf::BuildVisual(const ShelfCard& card, CardVisual* v) const {
  if (card.kind == CardKind::kFiles) {
    uint64_t total = 0;
    size_t existing = 0;
    bool first_is_dir = false;
    for (size_t i = 0; i < card.paths.size(); ++i) {
      const FileState st = StatFile(card.paths[i]);
      if (!st.exists) continue;
      ++existing;
      total += st.size;
      if (i == 0) first_is_dir = st.is_directory;
    }
    v->existing = existing;
    v->missing = existing == 0;
    const size_t n = card.paths.size();
    v->title = BaseName(card.paths[0]);
    if (n > 1) v->title += L" ほか" + std::to_wstring(n - 1) + L"個";
    if (v->missing) {
      v->sub = L"元のファイルが見つかりません";
    } else if (existing < n) {
      v->sub = std::to_wstring(n) + L"個のうち" +
               std::to_wstring(n - existing) + L"個が見つかりません";
    } else if (n == 1) {
      v->sub = first_is_dir ? L"フォルダー" : FormatSize(total);
    } else {
      v->sub = FormatSize(total);
    }
    if (card.from_download && existing == n) v->sub = L"ダウンロードしたファイル";
    if (v->icon == nullptr) {
      const std::wstring& path = card.paths[0];
      SHFILEINFOW sfi = {};
      UINT flags = SHGFI_ICON | SHGFI_LARGEICON;
      DWORD attrs = 0;
      // Network paths and missing files: the icon of the file type only (no
      // disk access, never waits for a server).
      if (v->missing || IsRemotePath(path)) {
        flags |= SHGFI_USEFILEATTRIBUTES;
        attrs = first_is_dir ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
      }
      if (::SHGetFileInfoW(path.c_str(), attrs, &sfi, sizeof(sfi), flags) != 0) {
        v->icon = sfi.hIcon;
      }
    }
  } else if (card.kind == CardKind::kImage) {
    v->title = L"画像";
    v->sub = std::to_wstring(card.image_width) + L" × " +
             std::to_wstring(card.image_height);
    DibInfo info;
    if (v->thumb == nullptr && ParseDibHeader(card.image, &info)) {
      const double k = std::min(
          1.0, std::min(static_cast<double>(kThumbPixels) / info.width,
                        static_cast<double>(kThumbPixels) / info.height));
      const int tw = std::max(1, static_cast<int>(info.width * k + 0.5));
      const int th = std::max(1, static_cast<int>(info.height * k + 0.5));
      HDC screen = ::GetDC(nullptr);
      HDC mem = ::CreateCompatibleDC(screen);
      HBITMAP bmp = ::CreateCompatibleBitmap(screen, tw, th);
      ::ReleaseDC(nullptr, screen);
      if (mem != nullptr && bmp != nullptr) {
        HGDIOBJ old = ::SelectObject(mem, bmp);
        RECT all = {0, 0, tw, th};
        HBRUSH white = ::CreateSolidBrush(kWhite);
        ::FillRect(mem, &all, white);
        ::DeleteObject(white);
        ::SetStretchBltMode(mem, HALFTONE);
        ::SetBrushOrgEx(mem, 0, 0, nullptr);
        ::StretchDIBits(mem, 0, 0, tw, th, 0, 0, info.width, info.height,
                        card.image.data() + info.bits_offset,
                        reinterpret_cast<const BITMAPINFO*>(card.image.data()),
                        DIB_RGB_COLORS, SRCCOPY);
        ::SelectObject(mem, old);
        v->thumb = bmp;
        v->thumb_w = tw;
        v->thumb_h = th;
      } else if (bmp != nullptr) {
        ::DeleteObject(bmp);
      }
      if (mem != nullptr) ::DeleteDC(mem);
    }
  }
}

void CopyShelf::AfterModelChange() {
  // A pinned card was put on, taken off, removed, edited or copied again.
  SavePins(false);
  // Forget what belonged to cards that are gone (closed or pushed out).
  std::vector<uint64_t> gone;
  for (const auto& [id, visual] : visuals_) {
    if (model_.Find(id) == nullptr) gone.push_back(id);
  }
  for (uint64_t id : gone) ForgetVisual(id);
  for (const ShelfCard& card : model_.cards()) {
    if (visuals_.count(card.id) == 0) BuildVisual(card, &visuals_[card.id]);
  }
  if (hover_id_ != 0 && model_.Find(hover_id_) == nullptr) {
    hover_id_ = 0;
    hover_part_ = Part::kNone;
  }
  // Chosen cards that are gone (or no longer text) are no longer chosen.
  selected_.erase(std::remove_if(selected_.begin(), selected_.end(),
                                 [this](uint64_t id) {
                                   const ShelfCard* c = model_.Find(id);
                                   return c == nullptr || !Selectable(*c);
                                 }),
                  selected_.end());
  if (select_anchor_ != 0 && model_.Find(select_anchor_) == nullptr) {
    select_anchor_ = 0;
  }
  if (fill_id_ != 0) {
    const ShelfCard* c = model_.Find(fill_id_);
    if (c == nullptr || !NeedsFill(*c)) CloseFill(false);
  }
  ocr_tried_.erase(std::remove_if(ocr_tried_.begin(), ocr_tried_.end(),
                                  [this](uint64_t id) {
                                    return model_.Find(id) == nullptr;
                                  }),
                   ocr_tried_.end());
  if (ocr_image_id_ != 0 && model_.Find(ocr_image_id_) == nullptr) {
    ocr_.Forget(ocr_image_id_);
    ocr_image_id_ = 0;
  }
  QueueImageTexts();
  Layout();
}

// Checks again whether the files are still there (when the shelf opens).
void CopyShelf::RefreshVisuals() {
  for (const ShelfCard& card : model_.cards()) {
    if (card.kind != CardKind::kFiles) continue;
    CardVisual& v = visuals_[card.id];
    const bool was_missing = v.missing;
    BuildVisual(card, &v);
    if (was_missing != v.missing && v.icon != nullptr) {
      ::DestroyIcon(v.icon);
      v.icon = nullptr;
      BuildVisual(card, &v);
    }
  }
}

void CopyShelf::TogglePin(uint64_t id) {
  const ShelfCard* card = model_.Find(id);
  if (card == nullptr) return;
  const bool pin = !card->pinned;
  switch (model_.SetPinned(id, pin)) {
    case PinResult::kDone:
      break;
    case PinResult::kTooMany:
      Flash(id, L"留められるのは20件までです", false);
      return;
    case PinResult::kImagesTooLarge:
      Flash(id, L"大きな画像は、これ以上留められません", false);
      return;
    case PinResult::kNotFound:
      return;
  }
  if (!SavePins(false)) {
    Flash(id, L"保存できませんでした（この棚には留めています）", false);
  } else {
    Flash(id, pin ? L"この棚に留めました（再起動しても残ります）"
                  : L"留めるのをやめました",
          true);
  }
  AfterModelChange();
}

void CopyShelf::Flash(uint64_t id, const wchar_t* text, bool ok) {
  flash_id_ = id;
  flash_text_ = text;
  flash_ok_ = ok;
  ::SetTimer(host_, kTimerFlash, ok ? 1200 : 2200, nullptr);
  if (panel_ != nullptr) ::InvalidateRect(panel_, nullptr, FALSE);
}

// --- Pinned cards on disk -----------------------------------------------------

namespace {

std::string PinImagePath(const std::string& name) {
  return FileUtil::JoinPath(ProfilePath(kSavedPinsDir), name);
}

// A new name for a pinned picture's file (letters, digits and '-' only, as
// IsPinImageFileName wants).
std::string NewPinImageName(int64_t copied_at) {
  static uint32_t counter = 0;
  return "img-" + std::to_string(copied_at > 0 ? copied_at : NowSeconds()) +
         "-" + std::to_string(::GetTickCount64() % 1000000) + "-" +
         std::to_string(++counter) + ".dib";
}

}  // namespace

void CopyShelf::LoadPinnedCards() {
  const auto contents = FileUtil::GetContents(ProfilePath(kSavedPinsFile));
  if (contents.ok()) {
    const uint64_t now = ::GetTickCount64();
    for (const SavedPin& pin : ParseSavedPins(*contents)) {
      ShelfCard card;
      card.kind = pin.kind;
      card.copied_at = pin.copied_at;
      card.added_ms = now;
      switch (pin.kind) {
        case CardKind::kText:
          card.text = Utf8ToWide(pin.text);
          card.is_template = pin.is_template;
          break;
        case CardKind::kFiles:
          // Files that are gone show "元のファイルが見つかりません".
          for (const std::string& path : pin.paths) {
            card.paths.push_back(Utf8ToWide(path));
          }
          break;
        case CardKind::kImage: {
          const auto bytes = FileUtil::GetContents(PinImagePath(pin.image_file));
          if (!bytes.ok() || bytes->empty() ||
              bytes->size() > ShelfModel::kMaxImageBytes) {
            continue;  // the picture's file is gone: the card goes too
          }
          card.image.assign(bytes->begin(), bytes->end());
          DibInfo info;
          if (!ParseDibHeader(card.image, &info)) continue;
          card.image_width = info.width;
          card.image_height = info.height;
          card.image_file = pin.image_file;
          break;
        }
      }
      model_.Restore(std::move(card));
    }
  }
  MigrateOldPins();
}

// The texts of the old blue pin (copy_pins.tsv, which was also a list of
// conversion candidates) become pinned text cards, once. Their copy time is
// not known, so they show no time and come after the cards that have one.
// The file is then renamed to copy_pins.tsv.old (kept, not deleted); nothing
// reads it any more.
void CopyShelf::MigrateOldPins() {
  const std::string old_path = ProfilePath(kOldPinsFile);
  const auto contents = FileUtil::GetContents(old_path);
  if (!contents.ok()) return;
  const uint64_t now = ::GetTickCount64();
  for (const std::string& line : ParsePinsFile(*contents)) {
    ShelfCard card;
    card.kind = CardKind::kText;
    card.text = Utf8ToWide(line);
    card.added_ms = now;
    if (model_.Restore(std::move(card)) == 0 &&
        model_.PinnedCount() >= ShelfModel::kMaxPinned) {
      break;  // the rest stays in copy_pins.tsv.old only
    }
  }
  if (!SavePins(/*force=*/true)) return;  // try again on the next start
  // If it cannot be renamed (e.g. locked), the cards are saved already and
  // the next start finds the same texts on the shelf (no duplicates).
  FileUtil::AtomicRename(old_path, ProfilePath(kOldPinsDone)).IgnoreError();
}

bool CopyShelf::SavePins(bool force) {
  // TakePinsChanged first, so that the flag never stays set.
  const bool changed = model_.TakePinsChanged();
  if (!changed && !force && !pins_unsaved_) return true;
  const std::string dir = ProfilePath(kSavedPinsDir);
  std::vector<SavedPin> pins;
  std::vector<std::string> used_files;
  bool ok = true;
  for (const ShelfCard& card : model_.cards()) {
    if (!card.pinned) continue;
    SavedPin pin;
    pin.kind = card.kind;
    pin.copied_at = card.copied_at;
    switch (card.kind) {
      case CardKind::kText:
        pin.text = WideToUtf8(card.text);
        pin.is_template = card.is_template;
        break;
      case CardKind::kFiles:
        for (const std::wstring& path : card.paths) {
          pin.paths.push_back(WideToUtf8(path));
        }
        break;
      case CardKind::kImage: {
        std::string name = card.image_file;
        if (name.empty()) {
          // Written once, when the picture gets the pin.
          name = NewPinImageName(card.copied_at);
          FileUtil::CreateDirectory(dir).IgnoreError();
          const std::string_view bytes(
              reinterpret_cast<const char*>(card.image.data()),
              card.image.size());
          if (!WriteFileAtomically(PinImagePath(name), std::string(bytes))) {
            ok = false;
            continue;
          }
          model_.SetImageFile(card.id, name);
        }
        pin.image_width = card.image_width;
        pin.image_height = card.image_height;
        pin.image_file = name;
        used_files.push_back(name);
        break;
      }
    }
    pins.push_back(std::move(pin));
  }
  const std::string list_path = ProfilePath(kSavedPinsFile);
  if (pins.empty()) {
    if (FileUtil::FileExists(list_path).ok()) {
      ok = WriteFileAtomically(list_path, SerializeSavedPins(pins)) && ok;
    }
  } else {
    ok = WriteFileAtomically(list_path, SerializeSavedPins(pins)) && ok;
  }
  pins_unsaved_ = !ok;  // tried again after the next change
  if (!ok) return false;
  // Pictures that no pinned card names any more (unpinned or removed).
  // Only names the shelf writes itself are touched.
  WIN32_FIND_DATAW found = {};
  const std::wstring pattern = Utf8ToWide(dir) + L"\\*.dib";
  HANDLE find = ::FindFirstFileW(pattern.c_str(), &found);
  if (find != INVALID_HANDLE_VALUE) {
    std::vector<std::string> stale;
    do {
      if (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
      const std::string name = WideToUtf8(found.cFileName);
      if (!IsPinImageFileName(name)) continue;
      if (std::find(used_files.begin(), used_files.end(), name) ==
          used_files.end()) {
        stale.push_back(name);
      }
    } while (::FindNextFileW(find, &found));
    ::FindClose(find);
    for (const std::string& name : stale) {
      FileUtil::UnlinkIfExists(PinImagePath(name)).IgnoreError();
    }
  }
  return true;
}

void CopyShelf::RemoveCard(uint64_t id) {
  if (edit_ != nullptr && edit_id_ == id) EndEdit(false, /*relayout=*/false);
  if (const ShelfCard* card = model_.Find(id);
      card != nullptr && card->kind == CardKind::kImage) {
    DeleteDragFiles(DragFolderPath(), 0);  // nothing of it stays on disk
  }
  model_.Remove(id);
  AfterModelChange();
}

// --- In-place edit ---------------------------------------------------------------

bool CopyShelf::CanEdit(const ShelfCard& card) {
  // A long text (over 20,000 characters) is not edited in the small box;
  // a click copies it, as files and pictures.
  return card.kind == CardKind::kText && !card.long_text;
}

void CopyShelf::StartEdit(uint64_t id, const POINT* click) {
  const ShelfCard* card = model_.Find(id);
  if (card == nullptr || !CanEdit(*card) || panel_ == nullptr || anim_) return;
  if (edit_ != nullptr) EndEdit(true, /*relayout=*/false);
  card = model_.Find(id);
  if (card == nullptr) return;
  int slot = SlotOfId(id);
  if (slot < 0) return;
  // The whole card in view.
  POINT pt = click != nullptr ? *click : POINT{0, 0};
  {
    const RECT r = SlotRect(slot);
    const RECT body = BodyRect();
    const int before = scroll_;
    if (r.top < body.top) {
      SetScroll(scroll_ - (body.top - r.top));
    } else if (r.bottom > body.bottom) {
      SetScroll(scroll_ + (r.bottom - body.bottom));
    }
    pt.y -= scroll_ - before;
  }
  const RECT er = EditRect(slot);
  edit_ = ::CreateWindowExW(
      0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_AUTOVSCROLL,
      er.left, er.top, er.right - er.left, er.bottom - er.top, panel_, nullptr,
      ::GetModuleHandleW(nullptr), nullptr);
  if (edit_ == nullptr) return;
  edit_id_ = id;
  ++edit_serial_;
  ::SendMessageW(edit_, WM_SETFONT, reinterpret_cast<WPARAM>(font_), FALSE);
  ::SendMessageW(edit_, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN,
                 MAKELPARAM(0, 0));
  ::SendMessageW(edit_, EM_SETLIMITTEXT, 65000, 0);
  const std::wstring text = ToEditText(card->text);
  ::SetWindowTextW(edit_, text.c_str());
  ::SendMessageW(edit_, EM_EMPTYUNDOBUFFER, 0, 0);
  PositionEdit();  // two lines when the text needs them
  SubclassEdit(edit_);

  // The caret where the text was clicked.
  const int length = static_cast<int>(text.size());
  int caret = length;
  if (click != nullptr && length > 0) {
    POINT p = pt;
    ::MapWindowPoints(panel_, edit_, &p, 1);
    const LRESULT pos =
        ::SendMessageW(edit_, EM_CHARFROMPOS, 0, MAKELPARAM(p.x, p.y));
    int index = static_cast<int>(LOWORD(pos));
    if (index >= 0 && index < length) {
      // EM_CHARFROMPOS gives the character under the point (the last one
      // when the point is after the end): step behind it when the click
      // was on its right half.
      const LRESULT here = ::SendMessageW(
          edit_, EM_POSFROMCHAR, static_cast<WPARAM>(index), 0);
      const int x0 = static_cast<short>(LOWORD(here));
      const int y0 = static_cast<short>(HIWORD(here));
      int x1 = -1;
      if (index + 1 < length) {
        const LRESULT next =
            ::SendMessageW(edit_, EM_POSFROMCHAR,
                           static_cast<WPARAM>(index + 1), 0);
        if (next != -1 && static_cast<short>(HIWORD(next)) == y0) {
          x1 = static_cast<short>(LOWORD(next));
        }
      }
      const wchar_t c = text[static_cast<size_t>(index)];
      if (c != L'\r' && c != L'\n') {
        if (x1 > x0) {
          if (p.x >= (x0 + x1) / 2) ++index;
        } else if (p.x > x0 + S(4)) {
          ++index;
        }
      }
    }
    caret = std::clamp(index, 0, length);
  }
  ::SendMessageW(edit_, EM_SETSEL, static_cast<WPARAM>(caret),
                 static_cast<LPARAM>(caret));
  ::SendMessageW(edit_, EM_SCROLLCARET, 0, 0);

  // Only while editing may the shelf take the keyboard focus.
  if (fill_id_ != 0) CloseFill(false);
  edit_prev_foreground_ = ForegroundToReturnTo();
  const LONG_PTR ex = ::GetWindowLongPtrW(panel_, GWL_EXSTYLE);
  ::SetWindowLongPtrW(panel_, GWL_EXSTYLE, ex & ~WS_EX_NOACTIVATE);
  ::SetForegroundWindow(panel_);
  ::SetFocus(edit_);
  hover_id_ = 0;
  hover_part_ = Part::kNone;
  HideTip();
  UpdateTip();
  ::InvalidateRect(panel_, nullptr, FALSE);
  StartFade();
  UpdateTickTimer();
}

void CopyShelf::EndEdit(bool save, bool relayout) {
  if (edit_ == nullptr) return;
  const HWND edit = edit_;
  const uint64_t id = edit_id_;
  std::wstring edited;
  if (save) {
    const int n = ::GetWindowTextLengthW(edit);
    if (n > 0) {
      edited.resize(static_cast<size_t>(n) + 1);
      const int got = ::GetWindowTextW(edit, edited.data(), n + 1);
      edited.resize(static_cast<size_t>(std::max(0, got)));
    }
  }
  const bool had_foreground = ::GetForegroundWindow() == panel_;
  // From here on the edit box's messages (WM_KILLFOCUS on its way out) are
  // ignored: edit_ is cleared and the serial number moves on.
  edit_ = nullptr;
  edit_id_ = 0;
  ++edit_serial_;
  ::DestroyWindow(edit);
  if (panel_ != nullptr && !HasKeyboardChild()) {
    const LONG_PTR ex = ::GetWindowLongPtrW(panel_, GWL_EXSTYLE);
    ::SetWindowLongPtrW(panel_, GWL_EXSTYLE, ex | WS_EX_NOACTIVATE);
  }
  // Give the keyboard back to the app that had it, unless the person has
  // already gone to another window.
  const HWND previous = edit_prev_foreground_;
  edit_prev_foreground_ = nullptr;
  if (had_foreground && previous != nullptr && previous != panel_ &&
      ::IsWindow(previous)) {
    ::SetForegroundWindow(previous);
  }
  if (open_ && retract_at_ != 0) {
    retract_at_ = std::max(retract_at_, ::GetTickCount64() + kLeaveDelayMs);
  }
  if (save) ApplyEdit(id, edited);
  if (relayout) {
    Layout();
    UpdateTickTimer();
  } else if (panel_ != nullptr) {
    ::InvalidateRect(panel_, nullptr, FALSE);
  }
}

void CopyShelf::ApplyEdit(uint64_t id, const std::wstring& edited) {
  const ShelfCard* card = model_.Find(id);
  if (card == nullptr || card->kind != CardKind::kText) return;
  const std::wstring old_text = card->text;
  const std::wstring text = FromEditText(edited, old_text);
  if (text == old_text) return;
  if (text.empty()) {
    Flash(id, L"空にはできません（消すときは右クリック →「消す」）", false);
    return;
  }
  if (!model_.EditText(id, text)) return;
  // A pinned card: AfterModelChange saves the new text.
  Flash(id, L"書き換えました", true);
  AfterModelChange();
}

// Keeps the edit box over its card (cards move when others come or go).
void CopyShelf::PositionEdit() {
  if (edit_ == nullptr) return;
  const ShelfCard* card = model_.Find(edit_id_);
  int slot = SlotOfId(edit_id_);
  if (card == nullptr || slot < 0 || !CanEdit(*card)) {
    EndEdit(false, /*relayout=*/false);
    return;
  }
  const RECT r = SlotRect(slot);
  const RECT body = BodyRect();
  if (r.top < body.top) {
    scroll_ = std::clamp(scroll_ - static_cast<int>(body.top - r.top), 0,
                         MaxScroll());
  } else if (r.bottom > body.bottom) {
    scroll_ = std::clamp(scroll_ + static_cast<int>(r.bottom - body.bottom),
                         0, MaxScroll());
  }
  const RECT er = EditRect(slot);
  ::SetWindowPos(edit_, nullptr, er.left, er.top, er.right - er.left,
                 er.bottom - er.top, SWP_NOZORDER | SWP_NOACTIVATE);
}

LRESULT CopyShelf::OnEdit(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
  const WNDPROC old_proc = edit_class_proc_;
  const bool shift_down = ::GetKeyState(VK_SHIFT) < 0;
  const bool ctrl_down = ::GetKeyState(VK_CONTROL) < 0;
  if (hwnd != nullptr && hwnd == search_edit_) {
    switch (msg) {
      case WM_SETFOCUS:
        search_focused_ = true;
        if (::GetForegroundWindow() != panel_) {
          ::PostMessageW(panel_, kTakeKeyboardMessage, 0, 0);
        }
        ::InvalidateRect(panel_, nullptr, FALSE);
        UpdateEscHotKey();
        UpdateTickTimer();
        break;
      case WM_KILLFOCUS: {
        search_focused_ = false;
        // The keyboard left the shelf (not to another box on it).
        const HWND to = reinterpret_cast<HWND>(wp);
        const bool to_child = to != nullptr && ::GetParent(to) == panel_;
        if (!to_child && edit_ == nullptr && fill_id_ == 0) {
          ReleaseKeyboard(false);
        }
        ::InvalidateRect(hwnd, nullptr, TRUE);
        break;
      }
      case WM_KEYDOWN:
        if (wp == VK_ESCAPE) {
          // Esc: the words first, then the chosen cards, then the keyboard
          // goes back to the app.
          if (!search_query_.empty()) {
            ClearSearch();
          } else if (!selected_.empty()) {
            ClearSelection();
          } else {
            ReleaseKeyboard(true);
          }
          return 0;
        }
        if (ctrl_down && wp == 'A') {
          ::SendMessageW(hwnd, EM_SETSEL, 0, -1);
          return 0;
        }
        if (wp == VK_RETURN) return 0;
        break;
      case WM_CHAR:
        if (wp == L'\r' || wp == 0x1B || wp == 0x01 || wp == L'\n') return 0;
        break;
      case WM_PAINT: {
        const LRESULT r = ::CallWindowProcW(old_proc, hwnd, msg, wp, lp);
        if (::GetWindowTextLengthW(hwnd) == 0) {
          // The gray "検索" while the box is empty.
          HDC dc = ::GetDC(hwnd);
          RECT rc = {};
          ::SendMessageW(hwnd, EM_GETRECT, 0, reinterpret_cast<LPARAM>(&rc));
          HGDIOBJ old_font = ::SelectObject(dc, font_);
          ::SetBkMode(dc, TRANSPARENT);
          ::SetTextColor(dc, look_.sub);
          ::DrawTextW(dc, L"検索", -1, &rc,
                      DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);
          ::SelectObject(dc, old_font);
          ::ReleaseDC(hwnd, dc);
        }
        return r;
      }
      default:
        break;
    }
  } else if (hwnd != nullptr && fill_id_ != 0 &&
             std::find(fill_edits_.begin(), fill_edits_.end(), hwnd) !=
                 fill_edits_.end()) {
    switch (msg) {
      case WM_KEYDOWN:
        // Enter copies, Tab / Shift+Tab move, Esc puts the box away. (While
        // the input method is converting, it takes these keys itself.)
        if (wp == VK_RETURN) {
          ::PostMessageW(panel_, kFillDoneMessage, 1, 0);
          return 0;
        }
        if (wp == VK_ESCAPE) {
          ::PostMessageW(panel_, kFillDoneMessage, 0, 0);
          return 0;
        }
        if (wp == VK_TAB) {
          const auto it =
              std::find(fill_edits_.begin(), fill_edits_.end(), hwnd);
          const size_t n = fill_edits_.size();
          size_t i = static_cast<size_t>(it - fill_edits_.begin());
          i = shift_down ? (i + n - 1) % n : (i + 1) % n;
          ::SetFocus(fill_edits_[i]);
          ::SendMessageW(fill_edits_[i], EM_SETSEL, 0, -1);
          return 0;
        }
        if (ctrl_down && wp == 'A') {
          ::SendMessageW(hwnd, EM_SETSEL, 0, -1);
          return 0;
        }
        break;
      case WM_CHAR:
        if (wp == L'\r' || wp == L'\t' || wp == 0x1B || wp == 0x01 ||
            wp == L'\n') {
          return 0;
        }
        break;
      default:
        break;
    }
  }
  if (hwnd == edit_) {
    const bool shift = ::GetKeyState(VK_SHIFT) < 0;
    const bool ctrl = ::GetKeyState(VK_CONTROL) < 0;
    switch (msg) {
      case WM_KEYDOWN:
        // Enter saves, Shift+Enter is a new line, Esc cancels. (While the
        // input method is converting, it takes these keys itself.)
        if (wp == VK_RETURN && !shift) {
          ::PostMessageW(panel_, kEditDoneMessage, 1, edit_serial_);
          return 0;
        }
        if (wp == VK_ESCAPE) {
          ::PostMessageW(panel_, kEditDoneMessage, 0, edit_serial_);
          return 0;
        }
        if (ctrl && wp == 'A') {
          ::SendMessageW(hwnd, EM_SETSEL, 0, -1);
          return 0;
        }
        break;
      case WM_CHAR:
        // No beep and no line break for the keys handled above (0x01 is
        // Ctrl+A).
        if ((wp == L'\r' && !shift) || wp == 0x1B || wp == 0x01) return 0;
        break;
      case WM_KILLFOCUS:
        // Clicking somewhere else saves.
        ::PostMessageW(panel_, kEditDoneMessage, 1, edit_serial_);
        break;
      default:
        break;
    }
  }
  if (msg == WM_NCDESTROY) {
    ::SetWindowLongPtrW(hwnd, GWLP_WNDPROC,
                        reinterpret_cast<LONG_PTR>(old_proc));
  }
  return ::CallWindowProcW(old_proc, hwnd, msg, wp, lp);
}

void CopyShelf::ActivateCard(uint64_t id) {
  const ShelfCard* card = model_.Find(id);
  if (card == nullptr) return;
  if (NeedsFill(*card)) {
    OpenFill(id);  // fill the blanks first
    return;
  }
  bool ok = false;
  switch (card->kind) {
    case CardKind::kText:
      ok = PutOnClipboard(TextItems(card->text));
      break;
    case CardKind::kFiles: {
      const std::vector<std::wstring> paths = ExistingPaths(*card);
      if (paths.empty()) {
        RefreshVisuals();
        Flash(id, L"元のファイルが見つかりません", false);
        return;
      }
      ok = PutOnClipboard(FileItems(paths));
      break;
    }
    case CardKind::kImage:
      ok = PutOnClipboard(ImageItems(card->image));
      break;
  }
  Flash(id, ok ? L"コピーしました" : L"コピーできませんでした", ok);
}

void CopyShelf::StartDrag(uint64_t id) {
  const ShelfCard* card = model_.Find(id);
  if (card == nullptr) return;
  if (NeedsFill(*card)) {
    down_id_ = 0;
    down_part_ = Part::kNone;
    if (::GetCapture() == panel_) ::ReleaseCapture();
    OpenFill(id);  // fill the blanks first, then copy
    return;
  }
  std::vector<ClipItem> items;
  std::wstring drag_file;
  switch (card->kind) {
    case CardKind::kText:
      items = TextItems(card->text);
      break;
    case CardKind::kFiles: {
      const std::vector<std::wstring> paths = ExistingPaths(*card);
      if (paths.empty()) {
        RefreshVisuals();
        Flash(id, L"元のファイルが見つかりません", false);
        return;
      }
      items = FileItems(paths);
      break;
    }
    case CardKind::kImage: {
      items = ImageItems(card->image);
      // Most programs take a dropped picture only as a file.
      drag_file = WriteDragImage(card->image);
      if (drag_file.empty()) break;
      const auto png = FileUtil::GetContents(WideToUtf8(drag_file));
      const UINT png_format = ::RegisterClipboardFormatW(L"PNG");
      if (png.ok() && png_format != 0) {
        items.push_back({png_format, Bytes(png->begin(), png->end())});
      }
      for (ClipItem& item : FileItems({drag_file})) {
        items.push_back(std::move(item));
      }
      break;
    }
  }
  IDataObject* data = new ShelfDataObject(std::move(items));
  IDropSource* source = new ShelfDropSource();
  DWORD effect = DROPEFFECT_NONE;
  in_drag_ = true;
  StartFade();
  ::ReleaseCapture();
  // Copy only: a drop never moves (or deletes) the original file.
  const HRESULT dropped =
      ::DoDragDrop(data, source, DROPEFFECT_COPY, &effect);
  in_drag_ = false;
  data->Release();
  source->Release();
  if (!drag_file.empty()) {
    // Not taken: the file goes now. Taken: after a while.
    if (dropped != DRAGDROP_S_DROP || effect == DROPEFFECT_NONE) {
      ::DeleteFileW(drag_file.c_str());
    } else if (host_ != nullptr) {
      ::SetTimer(host_, kTimerDragFiles, 60 * 1000, nullptr);
    }
  }
  down_id_ = 0;
  down_part_ = Part::kNone;
  hover_id_ = 0;
  hover_part_ = Part::kNone;
  if (open_ && retract_at_ != 0) {
    retract_at_ = std::max(retract_at_, ::GetTickCount64() + kLeaveDelayMs);
  }
  StartFade();
  if (panel_ != nullptr) ::InvalidateRect(panel_, nullptr, FALSE);
}

// --- Drop target ------------------------------------------------------------------

bool CopyShelf::CanAccept(IDataObject* data) const {
  if (data == nullptr || in_drag_ || !enabled_) return false;
  FORMATETC files = {CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
  FORMATETC text = {CF_UNICODETEXT, nullptr, DVASPECT_CONTENT, -1,
                    TYMED_HGLOBAL};
  return data->QueryGetData(&files) == S_OK ||
         data->QueryGetData(&text) == S_OK;
}

void CopyShelf::OnDragOver() { drag_seen_ms_ = ::GetTickCount64(); }

void CopyShelf::OnDragEnter() {
  drag_over_ = true;
  drag_seen_ms_ = ::GetTickCount64();
  if (in_drag_ || !enabled_) return;
  OpenPanel(OpenReason::kDrag);
}

void CopyShelf::OnDragLeave() {
  drag_over_ = false;
  if (open_ && open_reason_ != OpenReason::kCopy) {
    retract_at_ = ::GetTickCount64() + kLeaveDelayMs;
  }
}

void CopyShelf::OnDrop(IDataObject* data) {
  const uint64_t now = ::GetTickCount64();
  uint64_t id = 0;
  FORMATETC files = {CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
  STGMEDIUM medium = {};
  if (data->GetData(&files, &medium) == S_OK) {
    if (medium.tymed == TYMED_HGLOBAL) {
      id = model_.AddFiles(PathsFromHDrop(static_cast<HDROP>(medium.hGlobal)),
                           now, /*from_download=*/false, NowSeconds());
    }
    ::ReleaseStgMedium(&medium);
  }
  if (id == 0) {
    FORMATETC text = {CF_UNICODETEXT, nullptr, DVASPECT_CONTENT, -1,
                      TYMED_HGLOBAL};
    STGMEDIUM tm = {};
    if (data->GetData(&text, &tm) == S_OK) {
      if (tm.tymed == TYMED_HGLOBAL) {
        Bytes bytes;
        if (ReadHGlobal(tm.hGlobal, &bytes,
                        (ShelfModel::kMaxKeptChars + 1) * sizeof(wchar_t))) {
          const wchar_t* p = reinterpret_cast<const wchar_t*>(bytes.data());
          const size_t max_chars = bytes.size() / sizeof(wchar_t);
          size_t n = 0;
          while (n < max_chars && p[n] != L'\0') ++n;
          id = model_.AddText(std::wstring(p, n), now, NowSeconds());
        }
      }
      ::ReleaseStgMedium(&tm);
    }
  }
  if (id == 0) return;
  AfterModelChange();
  glow_until_ = now + kGlowMs;
  UpdateTickTimer();
}

// --- Downloads ----------------------------------------------------------------------

void CopyShelf::ApplyDownloads(bool on) {
  if (on == watcher_.running()) return;
  if (on) {
    watcher_.Start(host_, kDownloadMessage);
  } else {
    watcher_.Stop();
    pending_downloads_.clear();
    ::KillTimer(host_, kTimerDownloads);
  }
}

void CopyShelf::OnDownloadFile(std::wstring path) {
  if (!watcher_.running()) return;
  for (const PendingDownload& p : pending_downloads_) {
    if (p.path == path) return;
  }
  if (pending_downloads_.size() >= 64) return;
  PendingDownload pending;
  pending.path = std::move(path);
  pending.first_ms = ::GetTickCount64();
  pending_downloads_.push_back(std::move(pending));
  ::SetTimer(host_, kTimerDownloads, 1000, nullptr);
}

void CopyShelf::CheckDownloads() {
  const uint64_t now = ::GetTickCount64();
  bool added = false;
  for (size_t i = 0; i < pending_downloads_.size();) {
    PendingDownload& p = pending_downloads_[i];
    DownloadObservation obs;
    WIN32_FILE_ATTRIBUTE_DATA data = {};
    if (::GetFileAttributesExW(p.path.c_str(), GetFileExInfoStandard, &data)) {
      obs.exists = true;
      obs.is_directory =
          (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
      obs.hidden_or_system =
          (data.dwFileAttributes &
           (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM |
            FILE_ATTRIBUTE_TEMPORARY)) != 0;
      obs.size = (static_cast<uint64_t>(data.nFileSizeHigh) << 32) |
                 data.nFileSizeLow;
      for (const wchar_t* suffix : {L".part", L".crdownload", L".partial"}) {
        if (::GetFileAttributesW((p.path + suffix).c_str()) !=
            INVALID_FILE_ATTRIBUTES) {
          obs.partial_sibling = true;
        }
      }
      if (!obs.is_directory) {
        // Fails while another program still has the file open for writing.
        HANDLE f = ::CreateFileW(p.path.c_str(), GENERIC_READ, FILE_SHARE_READ,
                                 nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL,
                                 nullptr);
        if (f != INVALID_HANDLE_VALUE) {
          obs.openable = true;
          ::CloseHandle(f);
        }
      }
    }
    const DownloadDecision decision = DecideDownload(&p, obs, now);
    if (decision == DownloadDecision::kWait) {
      ++i;
      continue;
    }
    if (decision == DownloadDecision::kReady &&
        model_.AddFiles({p.path}, now, /*from_download=*/true,
                        NowSeconds()) != 0) {
      added = true;
    }
    pending_downloads_.erase(pending_downloads_.begin() +
                             static_cast<std::ptrdiff_t>(i));
  }
  if (pending_downloads_.empty()) ::KillTimer(host_, kTimerDownloads);
  if (added) {
    // Added quietly: the handle count goes up and glows; the shelf stays
    // closed.
    AfterModelChange();
    glow_until_ = now + kGlowMs;
    UpdateTickTimer();
    StartFade();
  }
}

// --- Showing ------------------------------------------------------------------------

HMONITOR CopyShelf::MonitorForPlace(ShelfRect* work) const {
  const ShelfPlace& place = moving_ ? move_place_ : place_;
  HMONITOR monitor = nullptr;
  if (place.has_position) {
    monitor = ::MonitorFromPoint(POINT{place.x, place.y},
                                 MONITOR_DEFAULTTONEAREST);
  } else {
    // The default place is on the monitor with the taskbar (the primary one).
    monitor = ::MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
  }
  MONITORINFO mi = {};
  mi.cbSize = sizeof(mi);
  if (monitor != nullptr && ::GetMonitorInfoW(monitor, &mi)) {
    *work = ToShelfRect(mi.rcWork);
  } else {
    RECT r = {};
    ::SystemParametersInfoW(SPI_GETWORKAREA, 0, &r, 0);
    *work = ToShelfRect(r);
  }
  return monitor;
}

ShelfPlace CopyShelf::EffectivePlace(const ShelfRect& work) const {
  const ShelfPlace& place = moving_ ? move_place_ : place_;
  if (place.has_position) return place;
  ShelfPlace def = DefaultPlace(work, S(kHandleLen), S(kMargin));
  def.open_pinned = place.open_pinned;
  return def;
}

// Measured on where the windows really are now (after a move, a resize or
// in the middle of the animation), with a small slack: the gap between the
// handle and the shelf next to it.
bool CopyShelf::CursorOverShelf() const {
  POINT pt;
  if (!::GetCursorPos(&pt)) return false;
  const int slack = S(kHandleGap) + S(2);
  for (HWND w : {handle_, panel_}) {
    if (w == nullptr || !::IsWindowVisible(w)) continue;
    RECT r = {};
    if (!::GetWindowRect(w, &r)) continue;
    ::InflateRect(&r, slack, slack);
    if (::PtInRect(&r, pt)) return true;
  }
  return false;
}

void CopyShelf::SetPanelRegion(int width, int height, int radius) {
  if (panel_ == nullptr) return;
  region_w_ = width;
  region_h_ = height;
  ::SetWindowRgn(panel_,
                 ::CreateRoundRectRgn(0, 0, width + 1, height + 1, radius * 2,
                                      radius * 2),
                 TRUE);
}

void CopyShelf::Layout() {
  if (handle_ == nullptr || panel_ == nullptr) return;
  ShelfRect work;
  const HMONITOR monitor = MonitorForPlace(&work);

  // A shelf that was dragged or resized has its own place, on the monitor
  // it is on. A place that is on no monitor any more (a monitor was
  // unplugged, the resolution changed) is not used: the shelf opens next to
  // the handle again.
  HMONITOR panel_monitor = monitor;
  ShelfRect panel_work = work;
  bool free_panel = false;
  if (place_.has_panel_pos) {
    const int guess_w = place_.has_panel_size ? S(place_.panel_w)
                                              : S(kCardW + 16);
    const int guess_h = place_.has_panel_size ? S(place_.panel_h) : S(160);
    const RECT guess = {place_.panel_x, place_.panel_y,
                        place_.panel_x + std::max(1, guess_w),
                        place_.panel_y + std::max(1, guess_h)};
    const HMONITOR m = ::MonitorFromRect(&guess, MONITOR_DEFAULTTONULL);
    MONITORINFO mi = {};
    mi.cbSize = sizeof(mi);
    if (m != nullptr && ::GetMonitorInfoW(m, &mi)) {
      panel_monitor = m;
      panel_work = ToShelfRect(mi.rcWork);
      free_panel = true;
    }
  }
  const uint32_t dpi = DpiOfMonitor(free_panel ? panel_monitor : monitor);
  if (dpi != dpi_ || font_ == nullptr) {
    dpi_ = dpi;
    MakeFonts();
    if (edit_ != nullptr) {
      ::SendMessageW(edit_, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
    }
    if (search_edit_ != nullptr) {
      ::SendMessageW(search_edit_, WM_SETFONT,
                     reinterpret_cast<WPARAM>(font_), TRUE);
    }
    for (HWND e : fill_edits_) {
      ::SendMessageW(e, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
    }
  }
  const ShelfPlace place = EffectivePlace(work);
  edge_ = place.edge;
  const ShelfRect handle = HandleRect(place, work, S(kHandleLen),
                                      S(kHandleThick));

  // All cards, in drawing order: the newest on top, older ones below,
  // wherever the handle is (pinned cards are not put apart).
  // With words in the search box, only the cards that match.
  visible_ = SearchShown() && !search_query_.empty()
                 ? model_.IdsMatching(search_query_)
                 : model_.IdsNewestFirst();
  const auto& cards = model_.cards();

  const int pad = S(8);
  const int slot_h = S(kCardH) + S(kGap);
  const ShelfRect& area = free_panel ? panel_work : work;
  const int space =
      free_panel ? area.height() : PanelSpace(handle, edge_, work,
                                              S(kHandleGap));
  int width = 0;
  int height = 0;
  if (place_.has_panel_size) {
    // The size the person gave it, every time.
    width = S(place_.panel_w);
    height = S(place_.panel_h);
  } else {
    // As tall as all the cards (not only the ones found), so the shelf
    // does not jump while typing in the search box.
    const int slots = std::max<int>(1, static_cast<int>(model_.size()));
    width = S(kCardW) + 2 * pad;
    height = pad + S(kHeaderH) + slots * slot_h - S(kGap) + pad;
  }
  const int max_w = std::max(1, area.width());
  const int max_h = std::max(1, area.height());
  width = std::clamp(width, std::min(S(kMinPanelW), max_w), max_w);
  notice_h_ = MeasureNotice(width - 2 * pad);
  if (!place_.has_panel_size) {
    if (SearchShown()) height += S(kSearchH) + S(kSearchGap);
    if (notice_h_ > 0) height += notice_h_ + S(kSearchGap);
    if (BarShown()) height += S(kBarH);
    height = std::min(height, std::max(S(kMinPanelH), space));
  }
  if (fill_id_ != 0) {
    // Room for the box with the blanks next to its card: above it when the
    // cards there leave enough, else under it.
    const int chrome = pad + S(kHeaderH) + pad +
                       (SearchShown() ? S(kSearchH) + S(kSearchGap) : 0) +
                       (notice_h_ > 0 ? notice_h_ + S(kSearchGap) : 0) +
                       (BarShown() ? S(kBarH) : 0);
    const int above = std::max(0, SlotOfId(fill_id_)) * slot_h - scroll_;
    const int box = S(3) + FillHeight() + S(1);
    if (above < box) {
      height = std::max(height, chrome + above + S(kCardH) + box);
    }
  }
  height = std::clamp(height, std::min(S(kMinPanelH), max_h), max_h);

  ShelfRect panel;
  if (panel_drag_ != PanelDrag::kNone && panel_drag_started_) {
    panel = ToShelfRect(panel_rect_);  // being moved / resized right now
  } else if (free_panel) {
    ShelfRect r;
    r.left = place_.panel_x;
    r.top = place_.panel_y;
    r.right = r.left + width;
    r.bottom = r.top + height;
    panel = ClampRectToWork(r, panel_work);
  } else {
    panel = PanelRect(handle, edge_, work, width, height, S(kHandleGap));
  }

  const RECT new_handle = {handle.left, handle.top, handle.right,
                           handle.bottom};
  const RECT new_panel = {panel.left, panel.top, panel.right, panel.bottom};
  const bool handle_moved = !::EqualRect(&new_handle, &handle_rect_);
  handle_rect_ = new_handle;
  panel_rect_ = new_panel;

  // A new card: show it (scrolled to the top, where the newest is), except
  // while a card is being edited.
  const uint64_t newest = cards.empty() ? 0 : cards.back().id;
  if (newest != last_newest_id_) {
    last_newest_id_ = newest;
    if (edit_ == nullptr) scroll_ = 0;
  }
  scroll_ = std::clamp(scroll_, 0, MaxScroll());

  if (handle_moved) {
    ::SetWindowRgn(handle_,
                   ::CreateRoundRectRgn(0, 0, handle.width() + 1,
                                        handle.height() + 1,
                                        S(kHandleThick), S(kHandleThick)),
                   FALSE);
  }

  const bool show_handle = enabled_ && !HandleHidden();
  const UINT flags = SWP_NOACTIVATE | SWP_NOOWNERZORDER |
                     (MenuIsOpen() ? SWP_NOZORDER : 0);
  ::SetWindowPos(handle_, HWND_TOPMOST, handle.left, handle.top,
                 handle.width(), handle.height(),
                 flags | (show_handle ? SWP_SHOWWINDOW : SWP_HIDEWINDOW));
  // A shelf "pinned open" stays only while the shelf is on; when it is off
  // the panel shows only when asked for (the language bar, the tray). It
  // never goes away while a card is being edited.
  const bool show_panel =
      !HandleHidden() &&
      (open_ || edit_ != nullptr || (place_.open_pinned && enabled_));
  const bool visible_now = ::IsWindowVisible(panel_) != FALSE;
  const bool animate = AnimationsOn();
  if (show_panel) {
    panel_hiding_ = false;
    if (anim_ && anim_opening_) {
      // Still growing: toward the new place, with what it shows now.
      anim_to_ = new_panel;
      if (anim_bitmap_ != nullptr) ::DeleteObject(anim_bitmap_);
      anim_bitmap_ = RenderPanelBitmap(panel.width(), panel.height());
      anim_bitmap_w_ = panel.width();
      anim_bitmap_h_ = panel.height();
    } else if (anim_) {
      StartPanelAnim(true, anim_rect_, new_panel);  // closing: turn around
    } else if (!visible_now && animate) {
      StartPanelAnim(true, new_handle, new_panel);  // out of the handle
    } else {
      if (panel.width() != region_w_ || panel.height() != region_h_) {
        SetPanelRegion(panel.width(), panel.height(), S(kRadius));
      }
      ::SetWindowPos(panel_, HWND_TOPMOST, panel.left, panel.top,
                     panel.width(), panel.height(), flags | SWP_SHOWWINDOW);
    }
  } else if (HandleHidden()) {
    StopPanelAnim(false);
    panel_alpha_ = 0;
    ::SetLayeredWindowAttributes(panel_, 0, 0, LWA_ALPHA);
    ::ShowWindow(panel_, SW_HIDE);
  } else if (anim_ && !anim_opening_) {
    // Already shrinking into the handle.
    anim_to_ = new_handle;
  } else if ((visible_now || anim_) && animate && !panel_hiding_) {
    RECT from = anim_rect_;
    if (!anim_) ::GetWindowRect(panel_, &from);
    StartPanelAnim(false, from, new_handle);  // back into the handle
  } else {
    StopPanelAnim(false);
    // Moved now, hidden at the end of its fade.
    if (panel.width() != region_w_ || panel.height() != region_h_) {
      SetPanelRegion(panel.width(), panel.height(), S(kRadius));
    }
    ::SetWindowPos(panel_, HWND_TOPMOST, panel.left, panel.top,
                   panel.width(), panel.height(), flags);
    panel_hiding_ = true;
  }
  ::InvalidateRect(handle_, nullptr, FALSE);
  ::InvalidateRect(panel_, nullptr, FALSE);
  PositionEdit();
  PositionSearch();
  PositionFill();
  UpdateEscHotKey();
  StartFade();
}

void CopyShelf::PositionSearch() {
  if (search_edit_ == nullptr || panel_ == nullptr) return;
  if (!SearchShown() || anim_) {
    if (::GetFocus() == search_edit_) ::SetFocus(panel_);
    ::ShowWindow(search_edit_, SW_HIDE);
    return;
  }
  const RECT r = SearchEditRect();
  ::SetWindowPos(search_edit_, HWND_TOP, r.left, r.top,
                 std::max<int>(1, r.right - r.left),
                 std::max<int>(1, r.bottom - r.top),
                 SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

void CopyShelf::OpenPanel(OpenReason reason) {
  if (HandleHidden() && reason != OpenReason::kShow) return;
  if (!enabled_ && reason != OpenReason::kShow && reason != OpenReason::kClick) {
    return;
  }
  if (reason == OpenReason::kShow) {
    // Asked for on purpose: also ends "青いボタンをしばらく隠す".
    hidden_for_fullscreen_ = false;
    hidden_by_user_ = false;
  }
  const uint64_t now = ::GetTickCount64();
  uint64_t until = 0;
  switch (reason) {
    case OpenReason::kCopy:
      until = seconds_ == 0 ? 0 : now + seconds_ * 1000ull;
      break;
    case OpenReason::kShow:
      until = seconds_ == 0
                  ? 0
                  : now + std::max<uint64_t>(kShowMinMs, seconds_ * 1000ull);
      break;
    case OpenReason::kHover:
    case OpenReason::kDrag:
    case OpenReason::kClick:
      until = now + kLeaveDelayMs;
      break;
  }
  if (!open_) {
    open_ = true;
    open_reason_ = reason;
    retract_at_ = until;
    RefreshVisuals();
  } else {
    // Already open: never shorten; "never retract" (0) wins.
    if (retract_at_ != 0) {
      retract_at_ = until == 0 ? 0 : std::max(retract_at_, until);
    }
    if (reason == OpenReason::kCopy || reason == OpenReason::kShow) {
      open_reason_ = reason;
    }
  }
  Layout();
  UpdateTickTimer();
}

void CopyShelf::ClosePanel() {
  if (edit_ != nullptr) EndEdit(true, /*relayout=*/false);
  CloseFill(false);
  if (search_focused_) {
    if (::GetFocus() == search_edit_) ::SetFocus(panel_);
    search_focused_ = false;
    ReleaseKeyboard(true);
  }
  search_query_.clear();
  if (search_edit_ != nullptr && ::GetWindowTextLengthW(search_edit_) > 0) {
    ::SetWindowTextW(search_edit_, L"");
  }
  selected_.clear();
  select_anchor_ = 0;
  if (!capture_reading_) {
    notice_text_.clear();
    if (host_ != nullptr) ::KillTimer(host_, kTimerNotice);
  }
  open_ = false;
  retract_at_ = 0;
  hover_id_ = 0;
  hover_part_ = Part::kNone;
  HideTip();
  UpdateTip();
  Layout();
  UpdateTickTimer();
}

// The × in the header: the shelf goes back into the handle (also a shelf
// "pinned open"). The handle stays, so a click on it opens the shelf again.
void CopyShelf::CloseFromButton() {
  if (place_.open_pinned) {
    place_.open_pinned = false;
    SavePlace();
  }
  ClosePanel();
}

void CopyShelf::UpdateTickTimer() {
  const bool need = open_ || (place_.open_pinned && !HandleHidden()) ||
                    edit_ != nullptr || search_focused_ || fill_id_ != 0 ||
                    drag_over_ || glow_until_ > ::GetTickCount64() ||
                    handle_hover_;
  if (need) {
    ::SetTimer(host_, kTimerTick, 250, nullptr);
  } else {
    ::KillTimer(host_, kTimerTick);
  }
}

void CopyShelf::OnTick() {
  const uint64_t now = ::GetTickCount64();
  const bool over = CursorOverShelf();
  ClearLeftovers(now, over);
  if (open_ && !place_.open_pinned) {
    const bool busy = over || drag_over_ || menu_open_ || in_drag_ ||
                      down_id_ != 0 || moving_ || edit_ != nullptr ||
                      fill_id_ != 0 || capture_reading_ ||
                      (search_focused_ && ::GetForegroundWindow() == panel_) ||
                      panel_drag_ != PanelDrag::kNone;
    if (busy && retract_at_ != 0) {
      retract_at_ = std::max(retract_at_, now + kLeaveDelayMs);
    }
    if (retract_at_ != 0 && now >= retract_at_) {
      ClosePanel();
      return;
    }
  }
  if (handle_hover_ && !over) {
    handle_hover_ = false;
    ::InvalidateRect(handle_, nullptr, FALSE);
  }
  if (glow_until_ != 0) {
    if (now >= glow_until_) glow_until_ = 0;
    ::InvalidateRect(handle_, nullptr, FALSE);
  }
  UpdateEscHotKey();
  StartFade();
  UpdateTickTimer();
}

void CopyShelf::ClearLeftovers(uint64_t now, bool over) {
  const bool button = AnyMouseButtonDown();
  // Something dragged over the shelf: an OLE drag always holds a button;
  // with none held, or no word from the drag for a second while the mouse
  // is away, the drag is over (DragLeave did not come).
  if (drag_over_ && !in_drag_ &&
      (!button || (now > drag_seen_ms_ + 1000 && !over))) {
    OnDragLeave();
    ::InvalidateRect(panel_, nullptr, FALSE);
  }
  // A press on a card, a move / resize of the shelf, an edit that no
  // longer has the keyboard: cleared when it looks left over two ticks in
  // a row (the end of a real press always comes before the timer).
  const bool press_left =
      !in_drag_ && !menu_open_ && !button &&
      (down_id_ != 0 || down_part_ != Part::kNone ||
       panel_drag_ != PanelDrag::kNone);
  const bool edit_left = (edit_ != nullptr || fill_id_ != 0) && !over &&
                         ::GetForegroundWindow() != panel_;
  if (!press_left && !edit_left) {
    stale_ticks_ = 0;
    return;
  }
  if (++stale_ticks_ < 2) return;
  stale_ticks_ = 0;
  if (press_left) {
    down_id_ = 0;
    down_part_ = Part::kNone;
    if (panel_drag_ != PanelDrag::kNone) {
      EndPanelDrag();
    } else if (panel_ != nullptr && ::GetCapture() == panel_) {
      ::ReleaseCapture();
    }
  }
  if (edit_left) {
    // The person went to another window: an edit is kept, filling in the
    // blanks is dropped.
    if (edit_ != nullptr) EndEdit(true);
    if (fill_id_ != 0) CloseFill(false);
  }
}

void CopyShelf::OnWatch() {
  // Choosing a part of the screen: the overlay itself covers the screen.
  if (capture_) return;
  const bool full_screen = FullScreenAppActive();
  if (full_screen != hidden_for_fullscreen_) {
    if (full_screen) {
      EndEdit(true, /*relayout=*/false);
      EndPanelDrag();
    }
    hidden_for_fullscreen_ = full_screen;
    if (full_screen) open_ = false;
    Layout();
    return;
  }
  // Other top-most windows (a game overlay, the taskbar after Explorer
  // restarts) may have gone over the handle: put it on top again, without
  // activating anything. An open menu and mio's own update window stay above.
  if (MenuIsOpen()) return;
  const HWND update = ::FindWindowW(
      nullptr, sakiyomi_process_names::kUpdateWindowTitle);
  if (update != nullptr && ::IsWindowVisible(update)) return;
  const auto reassert = [this](HWND w, const RECT& r) {
    if (w == nullptr || !::IsWindowVisible(w)) return;
    const POINT center = {(r.left + r.right) / 2, (r.top + r.bottom) / 2};
    const HWND top = ::WindowFromPoint(center);
    // (Under the pins' own tooltip it is on top already.)
    if (top != w && (tip_ == nullptr || top != tip_)) {
      ::SetWindowPos(w, HWND_TOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE |
                         SWP_NOOWNERZORDER);
    }
  };
  reassert(handle_, handle_rect_);
  if (!anim_) reassert(panel_, panel_rect_);
}

void CopyShelf::StartFade() {
  const bool over = CursorOverShelf();
  if (!enabled_ || HandleHidden()) {
    handle_alpha_target_ = 0;
  } else if (handle_hover_ || open_ || place_.open_pinned || moving_ ||
             glow_until_ != 0 || drag_over_) {
    handle_alpha_target_ = kFullAlpha;
  } else if (model_.empty()) {
    handle_alpha_target_ = kHandleEmptyAlpha;
  } else {
    handle_alpha_target_ = kHandleRestAlpha;
  }
  if (panel_hiding_ || HandleHidden() ||
      (!anim_ && !::IsWindowVisible(panel_))) {
    panel_alpha_target_ = 0;
  } else {
    panel_alpha_target_ =
        (over || drag_over_ || edit_ != nullptr ||
         panel_drag_ != PanelDrag::kNone)
            ? kFullAlpha
            : kPanelRestAlpha;
  }
  // While the shelf opens or closes, its opacity belongs to the animation.
  if (handle_alpha_ != handle_alpha_target_ ||
      (!anim_ && panel_alpha_ != panel_alpha_target_)) {
    ::SetTimer(host_, kTimerFade, 25, nullptr);
  }
}

void CopyShelf::OnFade() {
  const auto step = [](int* value, int target) {
    if (*value < target) {
      *value = std::min(target, *value + kFadeStep);
    } else if (*value > target) {
      *value = std::max(target, *value - kFadeStep);
    }
  };
  step(&handle_alpha_, handle_alpha_target_);
  ::SetLayeredWindowAttributes(handle_, 0, static_cast<BYTE>(handle_alpha_),
                               LWA_ALPHA);
  if (!anim_) {
    step(&panel_alpha_, panel_alpha_target_);
    ::SetLayeredWindowAttributes(panel_, 0, static_cast<BYTE>(panel_alpha_),
                                 LWA_ALPHA);
    if (panel_hiding_ && panel_alpha_ == 0) {
      ::ShowWindow(panel_, SW_HIDE);
      panel_hiding_ = false;
    }
  }
  if (handle_alpha_ == handle_alpha_target_ &&
      (anim_ || panel_alpha_ == panel_alpha_target_)) {
    ::KillTimer(host_, kTimerFade);
  }
}

void CopyShelf::MoveHandleTo(POINT cursor) {
  HMONITOR monitor = ::MonitorFromPoint(cursor, MONITOR_DEFAULTTONEAREST);
  MONITORINFO mi = {};
  mi.cbSize = sizeof(mi);
  if (!::GetMonitorInfoW(monitor, &mi)) return;
  const bool pinned = place_.open_pinned;
  move_place_ = PlaceFromDrop(cursor.x, cursor.y, ToShelfRect(mi.rcWork),
                              S(kSnap));
  move_place_.open_pinned = pinned;
  moving_ = true;
  Layout();
}

void CopyShelf::FinishMove() {
  if (!moving_) return;
  place_ = move_place_;
  moving_ = false;
  SavePlace();
  Layout();
}

// --- Moving and resizing the shelf ----------------------------------------------------

void CopyShelf::BeginPanelDrag(PanelDrag kind, int zone) {
  if (panel_ == nullptr || anim_) return;
  panel_drag_ = kind;
  resize_zone_ = zone;
  panel_drag_started_ = false;
  ::GetCursorPos(&panel_drag_pt_);
  panel_drag_rect_ = panel_rect_;
  ::SetCapture(panel_);
}

void CopyShelf::UpdatePanelDrag() {
  if (panel_drag_ == PanelDrag::kNone) return;
  POINT pt;
  if (!::GetCursorPos(&pt)) return;
  const int dx = pt.x - panel_drag_pt_.x;
  const int dy = pt.y - panel_drag_pt_.y;
  if (!panel_drag_started_) {
    if (std::abs(dx) <= ::GetSystemMetrics(SM_CXDRAG) &&
        std::abs(dy) <= ::GetSystemMetrics(SM_CYDRAG)) {
      return;
    }
    panel_drag_started_ = true;
    hover_id_ = 0;
    hover_part_ = Part::kNone;
  }
  RECT r = panel_drag_rect_;
  if (panel_drag_ == PanelDrag::kMove) {
    ::OffsetRect(&r, dx, dy);
  } else {
    const int min_w = S(kMinPanelW);
    const int min_h = S(kMinPanelH);
    if (resize_zone_ & kZoneLeft) {
      r.left = std::min<LONG>(r.left + dx, r.right - min_w);
    }
    if (resize_zone_ & kZoneRight) {
      r.right = std::max<LONG>(r.right + dx, r.left + min_w);
    }
    if (resize_zone_ & kZoneTop) {
      r.top = std::min<LONG>(r.top + dy, r.bottom - min_h);
    }
    if (resize_zone_ & kZoneBottom) {
      r.bottom = std::max<LONG>(r.bottom + dy, r.top + min_h);
    }
  }
  const int w = r.right - r.left;
  const int h = r.bottom - r.top;
  const bool resized = w != PanelWidth() || h != PanelHeight();
  panel_rect_ = r;
  if (resized) {
    SetPanelRegion(w, h, S(kRadius));
    scroll_ = std::clamp(scroll_, 0, MaxScroll());
  }
  ::SetWindowPos(panel_, HWND_TOPMOST, r.left, r.top, w, h,
                 SWP_NOACTIVATE | SWP_NOOWNERZORDER);
  if (resized) {
    ::InvalidateRect(panel_, nullptr, FALSE);
    ::UpdateWindow(panel_);
  }
}

void CopyShelf::EndPanelDrag() {
  const PanelDrag kind = panel_drag_;
  const bool started = panel_drag_started_;
  panel_drag_ = PanelDrag::kNone;
  panel_drag_started_ = false;
  if (panel_ != nullptr && ::GetCapture() == panel_) ::ReleaseCapture();
  if (kind == PanelDrag::kNone || !started) return;
  // Keep it on a monitor, and remember the place (and the size) for every
  // later open, also after a restart.
  RECT r = panel_rect_;
  const HMONITOR m = ::MonitorFromRect(&r, MONITOR_DEFAULTTONEAREST);
  MONITORINFO mi = {};
  mi.cbSize = sizeof(mi);
  ShelfRect c = ToShelfRect(r);
  if (m != nullptr && ::GetMonitorInfoW(m, &mi)) {
    c = ClampRectToWork(c, ToShelfRect(mi.rcWork));
  }
  place_.has_panel_pos = true;
  place_.panel_x = c.left;
  place_.panel_y = c.top;
  if (kind == PanelDrag::kResize) {
    place_.has_panel_size = true;
    place_.panel_w = std::max(1, Unscale(c.width()));
    place_.panel_h = std::max(1, Unscale(c.height()));
  }
  SavePlace();
  Layout();
  UpdateTickTimer();
}

// --- Opening / closing animation --------------------------------------------------

void CopyShelf::StartPanelAnim(bool opening, const RECT& from, const RECT& to) {
  if (panel_ == nullptr) return;
  const int w = PanelWidth();
  const int h = PanelHeight();
  if (w <= 0 || h <= 0) return;
  // Turning around keeps the picture; otherwise draw the shelf once at its
  // full size and stretch that picture while it moves.
  if (!anim_ || anim_bitmap_ == nullptr || anim_bitmap_w_ != w ||
      anim_bitmap_h_ != h || opening) {
    if (anim_bitmap_ != nullptr) ::DeleteObject(anim_bitmap_);
    anim_bitmap_ = RenderPanelBitmap(w, h);
    anim_bitmap_w_ = w;
    anim_bitmap_h_ = h;
  }
  if (anim_bitmap_ == nullptr) {
    // No picture (out of GDI memory): no animation.
    anim_ = false;
    ::KillTimer(host_, kTimerAnim);
    return;
  }
  const bool was_visible = ::IsWindowVisible(panel_) != FALSE;
  anim_ = true;
  anim_opening_ = opening;
  anim_from_ = from;
  anim_to_ = to;
  anim_rect_ = from;
  anim_start_ = ::GetTickCount64();
  anim_alpha_from_ = was_visible ? panel_alpha_ : 0;
  anim_alpha_to_ = opening ? (CursorOverShelf() ? kFullAlpha : kPanelRestAlpha)
                           : 0;
  CloseFill(false);
  PositionSearch();  // hidden while the picture moves
  hover_id_ = 0;
  hover_part_ = Part::kNone;
  HideTip();
  UpdateTip();
  ::KillTimer(host_, kTimerFade);
  ApplyAnimFrame(from, anim_alpha_from_);
  ::SetTimer(host_, kTimerAnim, 15, nullptr);
  StartFade();  // the handle's own fade goes on
}

void CopyShelf::ApplyAnimFrame(const RECT& r, int alpha) {
  const int w = std::max<int>(1, r.right - r.left);
  const int h = std::max<int>(1, r.bottom - r.top);
  const int full_w = std::max(1, PanelWidth());
  const int radius = std::max(2, S(kRadius) * w / full_w);
  anim_rect_ = r;
  panel_alpha_ = std::clamp(alpha, 0, 255);
  ::SetLayeredWindowAttributes(panel_, 0, static_cast<BYTE>(panel_alpha_),
                               LWA_ALPHA);
  SetPanelRegion(w, h, radius);
  ::SetWindowPos(panel_, HWND_TOPMOST, r.left, r.top, w, h,
                 SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_SHOWWINDOW);
  ::InvalidateRect(panel_, nullptr, FALSE);
  ::UpdateWindow(panel_);
}

void CopyShelf::OnAnim() {
  if (!anim_) {
    ::KillTimer(host_, kTimerAnim);
    return;
  }
  const uint64_t now = ::GetTickCount64();
  const double t =
      std::min(1.0, static_cast<double>(now - anim_start_) / kAnimMs);
  // Opening slows down at the end, closing speeds up into the handle.
  const double e = anim_opening_ ? 1.0 - (1.0 - t) * (1.0 - t) * (1.0 - t)
                                 : t * t;
  const int alpha = static_cast<int>(
      anim_alpha_from_ + (anim_alpha_to_ - anim_alpha_from_) * e + 0.5);
  ApplyAnimFrame(LerpRect(anim_from_, anim_to_, e), alpha);
  if (t >= 1.0) StopPanelAnim(true);
}

void CopyShelf::StopPanelAnim(bool finished) {
  if (!anim_) return;
  anim_ = false;
  ::KillTimer(host_, kTimerAnim);
  if (anim_bitmap_ != nullptr) ::DeleteObject(anim_bitmap_);
  anim_bitmap_ = nullptr;
  anim_bitmap_w_ = anim_bitmap_h_ = 0;
  if (panel_ == nullptr) return;
  if (finished && !anim_opening_) {
    ::ShowWindow(panel_, SW_HIDE);
    panel_alpha_ = 0;
    ::SetLayeredWindowAttributes(panel_, 0, 0, LWA_ALPHA);
    panel_hiding_ = false;
  } else if (finished) {
    panel_alpha_ = anim_alpha_to_;
    ::SetLayeredWindowAttributes(panel_, 0, static_cast<BYTE>(panel_alpha_),
                                 LWA_ALPHA);
  }
  // Back to its real place and size (hidden or not).
  SetPanelRegion(PanelWidth(), PanelHeight(), S(kRadius));
  ::SetWindowPos(panel_, HWND_TOPMOST, panel_rect_.left, panel_rect_.top,
                 PanelWidth(), PanelHeight(),
                 SWP_NOACTIVATE | SWP_NOOWNERZORDER);
  PositionSearch();
  ::InvalidateRect(panel_, nullptr, FALSE);
  StartFade();
}

// --- Geometry -------------------------------------------------------------------------

RECT CopyShelf::HeaderRect() const {
  const int pad = S(8);
  return RECT{pad, pad, PanelWidth() - pad, pad + S(kHeaderH)};
}

RECT CopyShelf::HeaderCloseRect() const {
  const RECT h = HeaderRect();
  const int size = std::min<int>(S(kButtonW), h.bottom - h.top);
  const int top = h.top + (h.bottom - h.top - size) / 2;
  return RECT{h.right - size, top, h.right, top + size};
}

// Where the cards are (they scroll inside it when they do not fit).
RECT CopyShelf::BodyRect() const {
  const int pad = S(8);
  int top = pad + S(kHeaderH);
  if (SearchShown()) top += S(kSearchH) + S(kSearchGap);
  if (notice_h_ > 0) top += notice_h_ + S(kSearchGap);
  int bottom = PanelHeight() - pad;
  if (BarShown()) bottom -= S(kBarH);
  return RECT{pad, top, PanelWidth() - pad, std::max(top, bottom)};
}

RECT CopyShelf::SlotRect(int slot) const {
  const RECT body = BodyRect();
  const int top = body.top + slot * (S(kCardH) + S(kGap)) - scroll_;
  return RECT{body.left, top, body.right, top + S(kCardH)};
}

RECT CopyShelf::GripRect(int slot) const {
  const RECT r = SlotRect(slot);
  const int left = r.left + S(2);
  return RECT{left, r.top, left + S(kGripW), r.bottom};
}

RECT CopyShelf::PinRect(int slot) const {
  const RECT r = SlotRect(slot);
  const int right = r.right - S(4);
  const int top = r.top + (S(kCardH) - S(kPinH)) / 2;
  return RECT{right - S(kPinW), top, right, top + S(kPinH)};
}

// Where the text of a card is, for |lines| lines (in the middle of the card).
RECT CopyShelf::TextRect(int slot, int lines) const {
  const RECT r = SlotRect(slot);
  const int h = std::min<int>(lines * line_h_, r.bottom - r.top);
  const int top = r.top + (r.bottom - r.top - h) / 2;
  const int right =
      (multi_paste_on_ ? CheckRect(slot).left : PinRect(slot).left) - S(4);
  return RECT{r.left + S(kGripW) + S(6), top, right, top + h};
}

// The edit box lies exactly over the text, so that nothing moves when a
// card is clicked. More than two lines scroll.
RECT CopyShelf::EditRect(int slot) const {
  const int lines =
      edit_ == nullptr
          ? 1
          : static_cast<int>(::SendMessageW(edit_, EM_GETLINECOUNT, 0, 0));
  return TextRect(slot, std::clamp(lines, 1, 2));
}

int CopyShelf::MaxScroll() const {
  const int n = static_cast<int>(visible_.size());
  if (n == 0) return 0;
  const int content = n * (S(kCardH) + S(kGap)) - S(kGap);
  const RECT body = BodyRect();
  return std::max(0, content - static_cast<int>(body.bottom - body.top));
}

void CopyShelf::SetScroll(int value) {
  const int v = std::clamp(value, 0, MaxScroll());
  if (v == scroll_) return;
  scroll_ = v;
  PositionEdit();
  if (panel_ != nullptr) ::InvalidateRect(panel_, nullptr, FALSE);
}

int CopyShelf::ResizeZoneAt(POINT pt) const {
  const int w = PanelWidth();
  const int h = PanelHeight();
  if (w <= 0 || h <= 0) return 0;
  const int band = std::max(2, S(kResizeBand));
  const int corner = S(kResizeCorner);
  int zone = 0;
  if (pt.x < band) {
    zone |= kZoneLeft;
  } else if (pt.x >= w - band) {
    zone |= kZoneRight;
  }
  if (pt.y < band) {
    zone |= kZoneTop;
  } else if (pt.y >= h - band) {
    zone |= kZoneBottom;
  }
  // Near a corner, an edge resizes both ways (easier to hit).
  if (zone & (kZoneLeft | kZoneRight)) {
    if (pt.y < corner) {
      zone |= kZoneTop;
    } else if (pt.y >= h - corner) {
      zone |= kZoneBottom;
    }
  }
  if (zone & (kZoneTop | kZoneBottom)) {
    if (pt.x < corner) {
      zone |= kZoneLeft;
    } else if (pt.x >= w - corner) {
      zone |= kZoneRight;
    }
  }
  return zone;
}

const ShelfCard* CopyShelf::CardAtSlot(int slot) const {
  if (slot < 0 || slot >= static_cast<int>(visible_.size())) return nullptr;
  return model_.Find(visible_[slot]);
}

int CopyShelf::SlotOfId(uint64_t id) const {
  for (int slot = 0; slot < static_cast<int>(visible_.size()); ++slot) {
    if (visible_[slot] == id) return slot;
  }
  return -1;
}

Hit CopyShelf::HitTest(POINT pt) const {
  Hit hit;
  const int zone = ResizeZoneAt(pt);
  if (zone != 0) {
    hit.part = Part::kResize;
    hit.zone = zone;
    return hit;
  }
  if (fill_id_ != 0 && ::PtInRect(&fill_rect_, pt)) {
    const RECT copy = FillCopyRect();
    const RECT cancel = FillCancelRect();
    if (::PtInRect(&copy, pt)) {
      hit.part = Part::kFillCopy;
    } else if (::PtInRect(&cancel, pt)) {
      hit.part = Part::kFillCancel;
    } else {
      hit.part = Part::kFill;
    }
    return hit;
  }
  const RECT close = HeaderCloseRect();
  if (::PtInRect(&close, pt)) {
    hit.part = Part::kHeaderClose;
    return hit;
  }
  const RECT capture = HeaderCaptureRect();
  if (capture.right > capture.left && ::PtInRect(&capture, pt)) {
    hit.part = Part::kHeaderCapture;
    return hit;
  }
  const RECT header = HeaderRect();
  if (::PtInRect(&header, pt)) {
    hit.part = Part::kHeader;
    return hit;
  }
  if (notice_h_ > 0) {
    const RECT notice = NoticeRect();
    if (::PtInRect(&notice, pt)) {
      hit.part = Part::kNotice;
      return hit;
    }
  }
  if (SearchShown()) {
    const RECT search = SearchRect();
    if (::PtInRect(&search, pt)) {
      const RECT clear = SearchClearRect();
      hit.part = !search_query_.empty() && ::PtInRect(&clear, pt)
                     ? Part::kSearchClear
                     : Part::kSearch;
      return hit;
    }
  }
  if (BarShown()) {
    const RECT bar = BarRect();
    if (::PtInRect(&bar, pt)) {
      const RECT paste = BarPasteRect();
      const RECT clear = BarClearRect();
      if (::PtInRect(&paste, pt)) {
        hit.part = Part::kBarPaste;
      } else if (::PtInRect(&clear, pt)) {
        hit.part = Part::kBarClear;
      } else {
        hit.part = Part::kBar;
      }
      return hit;
    }
  }
  hit.part = Part::kBackground;
  const RECT body = BodyRect();
  if (!::PtInRect(&body, pt)) return hit;
  for (int slot = 0; slot < static_cast<int>(visible_.size()); ++slot) {
    const RECT r = SlotRect(slot);
    if (!::PtInRect(&r, pt)) continue;
    const ShelfCard* card = CardAtSlot(slot);
    if (card == nullptr) return hit;
    hit.slot = slot;
    const RECT grip = GripRect(slot);
    const RECT pin = PinRect(slot);
    const RECT check = CheckRect(slot);
    if (::PtInRect(&pin, pt)) {
      hit.part = Part::kPin;
    } else if (Selectable(*card) && ::PtInRect(&check, pt)) {
      hit.part = Part::kCheck;
    } else if (::PtInRect(&grip, pt)) {
      hit.part = Part::kGrip;
    } else if (CanEdit(*card) && !NeedsFill(*card)) {
      hit.part = Part::kText;
    } else {
      hit.part = Part::kBody;
    }
    return hit;
  }
  return hit;
}

// --- Painting -------------------------------------------------------------------------

void CopyShelf::DrawHeader(HDC dc) {
  const RECT h = HeaderRect();
  const RECT close = HeaderCloseRect();
  const RECT capture = HeaderCaptureRect();
  const bool has_capture = capture.right > capture.left;
  const LONG text_right = has_capture ? capture.left - S(4) : close.left - S(4);
  RECT text = {h.left + S(6), h.top, text_right, h.bottom};
  std::wstring label = L"コピー棚";
  if (!enabled_) label += L"（オフ）";
  ::SelectObject(dc, font_bold_);
  ::SetTextColor(dc, look_.ink);
  RECT measure = text;
  ::DrawTextW(dc, label.c_str(), static_cast<int>(label.size()), &measure,
              DT_SINGLELINE | DT_LEFT | DT_NOPREFIX | DT_CALCRECT);
  ::DrawTextW(dc, label.c_str(), static_cast<int>(label.size()), &text,
              DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS |
                  DT_NOPREFIX);
  if (place_.open_pinned) {
    // "棚を画面に留める" is on (right-click menu): said quietly.
    RECT note = {measure.right + S(8), h.top, text_right, h.bottom};
    if (note.right > note.left) {
      const wchar_t* kNote = L"画面に留めています";
      ::SelectObject(dc, font_small_);
      ::SetTextColor(dc, look_.sub);
      ::DrawTextW(dc, kNote, -1, &note,
                  DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS |
                      DT_NOPREFIX);
    }
  }
  if (has_capture) {
    // 「画面から取る」: a small frame with corners, and the words.
    const bool hot_capture = hover_part_ == Part::kHeaderCapture;
    const COLORREF color = hot_capture ? look_.accent : look_.ink;
    const COLORREF ground = hot_capture ? look_.hover : look_.card;
    DrawRound(dc, capture, S(6), ground, ground);
    const int unit = std::max(1, S(1));
    const int box = S(11);
    ::SelectObject(dc, font_small_);
    SIZE words = {};
    ::GetTextExtentPoint32W(dc, L"画面から取る", 6, &words);
    const int width = capture.right - capture.left;
    const int bx = capture.left +
                   std::max<int>(S(6), (width - box - S(5) - words.cx) / 2);
    const int by = capture.top + (capture.bottom - capture.top - box) / 2;
    const int arm = S(4);
    HPEN pen = ::CreatePen(PS_SOLID, std::max(1, unit + unit / 2), color);
    HGDIOBJ old_pen = ::SelectObject(dc, pen);
    const POINT corners[4][3] = {
        {{bx, by + arm}, {bx, by}, {bx + arm, by}},
        {{bx + box - arm, by}, {bx + box, by}, {bx + box, by + arm}},
        {{bx + box, by + box - arm}, {bx + box, by + box},
         {bx + box - arm, by + box}},
        {{bx + arm, by + box}, {bx, by + box}, {bx, by + box - arm}}};
    for (const auto& c : corners) ::Polyline(dc, c, 3);
    ::SelectObject(dc, old_pen);
    ::DeleteObject(pen);
    RECT label = {bx + box + S(5), capture.top, capture.right - S(4),
                  capture.bottom};
    ::SetTextColor(dc, color);
    ::DrawTextW(dc, L"画面から取る", -1, &label,
                DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS |
                    DT_NOPREFIX);
  }
  // The close button, as on any window: red under the mouse.
  const bool hot = hover_part_ == Part::kHeaderClose;
  if (hot) DrawRound(dc, close, S(6), kCloseHot, kCloseHot);
  DrawCross(dc, close, S(5), std::max(1, S(1) + S(1) / 2),
            hot ? kWhite : look_.sub);
}

void CopyShelf::DrawHint(HDC dc) {
  RECT r = SlotRect(0);
  DrawRound(dc, r, S(kRadius), look_.card, look_.card);
  ::InflateRect(&r, -S(10), 0);
  const wchar_t* hint =
      enabled_ ? L"コピーしたものがここに並びます（ファイルや画像も）"
               : L"コピー棚はオフです。右クリックでオンにできます";
  ::SelectObject(dc, font_small_);
  ::SetTextColor(dc, look_.sub);
  ::DrawTextW(dc, hint, -1, &r,
              DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_END_ELLIPSIS |
                  DT_NOPREFIX);
}

// まとめて貼る: a circle next to the pin, seen under the mouse or once any
// card is chosen, with the card's place in the order of pasting.
void CopyShelf::DrawCheck(HDC dc, int slot, const ShelfCard& card) {
  const bool chosen = IsSelected(card.id);
  const bool hover = hover_id_ == card.id;
  if (!Selectable(card) || !(hover || chosen || !selected_.empty())) return;
  const RECT box = CheckRect(slot);
  const int d = S(16);
  const int x = box.left + (box.right - box.left - d) / 2;
  const int y = box.top + (box.bottom - box.top - d) / 2;
  RECT circle = {x, y, x + d - 1, y + d - 1};
  if (!chosen) {
    const bool hot = hover && hover_part_ == Part::kCheck;
    DrawRound(dc, circle, d / 2, look_.card, hot ? look_.accent : look_.faint);
    return;
  }
  DrawRound(dc, circle, d / 2, look_.accent_fill, look_.accent_fill);
  const auto it = std::find(selected_.begin(), selected_.end(), card.id);
  const std::wstring n =
      std::to_wstring(static_cast<int>(it - selected_.begin()) + 1);
  ::SelectObject(dc, font_small_);
  ::SetTextColor(dc, kWhite);
  circle.right += 1;
  circle.bottom += 1;
  ::DrawTextW(dc, n.c_str(), static_cast<int>(n.size()), &circle,
              DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_NOPREFIX);
}

void CopyShelf::DrawCard(HDC dc, int slot) {
  const ShelfCard* card = CardAtSlot(slot);
  if (card == nullptr) return;
  const RECT r = SlotRect(slot);
  const bool hover = hover_id_ == card->id;
  const bool editing = edit_ != nullptr && edit_id_ == card->id;
  const COLORREF ground = editing                  ? look_.card
                          : IsSelected(card->id)   ? look_.accent_soft
                          : hover                  ? look_.hover
                                                   : look_.card;
  DrawRound(dc, r, S(kRadius), ground, editing ? look_.accent : ground);

  // The grip: the sign that the card can be dragged (and a click on it
  // copies).
  DrawGrip(dc, GripRect(slot), std::max(1, S(1)),
           hover && hover_part_ == Part::kGrip ? look_.accent
           : hover                             ? look_.sub
                                               : look_.faint);
  // The push pin: always there, quiet grey until the mouse is on it, blue
  // (filled) while the card is pinned.
  DrawPushPin(dc, PinRect(slot), Scale(),
              card->pinned || (hover && hover_part_ == Part::kPin)
                  ? look_.accent
                  : look_.faint,
              card->pinned, ground);
  DrawCheck(dc, slot, *card);
  if (editing) return;  // the edit box shows the text

  auto it = visuals_.find(card->id);
  const CardVisual* v = it == visuals_.end() ? nullptr : &it->second;
  const RECT two = TextRect(slot, 2);
  int left = two.left;
  int right = two.right;
  if (card->kind == CardKind::kFiles && v != nullptr && v->icon != nullptr) {
    const int size = S(kIcon);
    const int top = r.top + (S(kCardH) - size) / 2;
    ::DrawIconEx(dc, left + (S(kThumb) - size) / 2, top, v->icon, size, size,
                 0, nullptr, DI_NORMAL);
    left += S(kThumb) + S(8);
  } else if (card->kind == CardKind::kImage && v != nullptr &&
             v->thumb != nullptr) {
    const int box = S(kThumb);
    const double k = std::min(static_cast<double>(box) / v->thumb_w,
                              static_cast<double>(box) / v->thumb_h);
    const int w = std::max(1, static_cast<int>(v->thumb_w * k));
    const int h = std::max(1, static_cast<int>(v->thumb_h * k));
    const int x = left + (box - w) / 2;
    const int y = r.top + (S(kCardH) - h) / 2;
    HDC mem = ::CreateCompatibleDC(dc);
    HGDIOBJ old = ::SelectObject(mem, v->thumb);
    ::SetStretchBltMode(dc, HALFTONE);
    ::SetBrushOrgEx(dc, 0, 0, nullptr);
    ::StretchBlt(dc, x, y, w, h, mem, 0, 0, v->thumb_w, v->thumb_h, SRCCOPY);
    ::SelectObject(mem, old);
    ::DeleteDC(mem);
    left += box + S(8);
  }
  if (templates_on_ && card->kind == CardKind::kText && card->is_template) {
    // 「定型文」: a click asks for the blanks instead of copying.
    const wchar_t* kBadge = L"定型文";
    ::SelectObject(dc, font_small_);
    SIZE size = {};
    ::GetTextExtentPoint32W(dc, kBadge, 3, &size);
    const int bw = static_cast<int>(size.cx) + S(10);
    const int bh = static_cast<int>(size.cy) + S(2);
    if (right - left > bw + S(40)) {
      const int top = r.top + (S(kCardH) - bh) / 2;
      RECT badge = {right - bw, top, right, top + bh};
      const COLORREF tint = hover || IsSelected(card->id) ? look_.card
                                                          : look_.accent_soft;
      DrawRound(dc, badge, S(4), tint, tint);
      ::SetTextColor(dc, look_.accent);
      ::DrawTextW(dc, kBadge, -1, &badge,
                  DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_NOPREFIX);
      right = badge.left - S(6);
    }
  }
  const int width = std::max(1, right - left);

  // Two lines of the text that was copied; for files and pictures, the name
  // and a smaller line under it.
  std::wstring first;
  std::wstring second;
  bool second_is_text = false;
  COLORREF second_color = look_.sub;
  bool missing = false;
  ::SelectObject(dc, font_);
  if (card->kind == CardKind::kText) {
    first = MakeShelfPreview(card->text, 2, 200);
    if (first.empty()) first = L"（空白）";
    const size_t line_end = first.find(L'\n');
    if (line_end != std::wstring::npos) {
      second = first.substr(line_end + 1);
      first.resize(line_end);
    } else {
      const size_t n = FitLine(dc, first, width);
      second = first.substr(n);
      first.resize(n);
    }
    second_is_text = !second.empty();
    if (card->is_template && templates_on_ &&
        TemplateBlankNames(card->text).empty()) {
      second = kTemplateHintText;  // how to make a blank
      second_is_text = false;
    }
  } else if (v != nullptr) {
    first = v->title;
    second = v->sub;
    missing = v->missing;
    if (missing) second_color = look_.danger;
  }
  if (flash_id_ == card->id && !flash_text_.empty()) {
    second = flash_text_;
    second_is_text = false;
    second_color = flash_ok_ ? look_.accent : look_.danger;
  }
  const RECT block = TextRect(slot, second.empty() ? 1 : 2);
  RECT line = {left, block.top, left + width, block.top + line_h_};
  constexpr UINT kLine = DT_SINGLELINE | DT_LEFT | DT_END_ELLIPSIS |
                         DT_NOPREFIX;
  ::SetTextColor(dc, missing ? look_.sub : look_.ink);
  ::DrawTextW(dc, first.c_str(), static_cast<int>(first.size()), &line, kLine);
  if (second.empty()) return;
  ::OffsetRect(&line, 0, line_h_);
  if (!second_is_text) {
    ::SelectObject(dc, font_small_);
    ::SetTextColor(dc, second_color);
  }
  ::DrawTextW(dc, second.c_str(), static_cast<int>(second.size()), &line,
              kLine | DT_VCENTER);
}

void CopyShelf::DrawPanelContent(HDC dc, int w, int h) {
  RECT all = {0, 0, w, h};
  const COLORREF back = look_.paper;
  HBRUSH brush = ::CreateSolidBrush(back);
  ::FillRect(dc, &all, brush);
  ::DeleteObject(brush);
  DrawRound(dc, RECT{0, 0, w - 1, h - 1}, S(kRadius),
            drag_over_ ? Blend(back, kGlow, 0.12) : back,
            drag_over_ ? kGlow : look_.line);
  ::SetBkMode(dc, TRANSPARENT);
  DrawHeader(dc);
  if (SearchShown()) DrawSearch(dc);
  if (notice_h_ > 0) {
    RECT n = NoticeRect();
    DrawRound(dc, n, S(kRadius), look_.accent_soft, look_.accent_soft);
    ::InflateRect(&n, -S(12), -S(8));
    ::SelectObject(dc, font_small_);
    ::SetTextColor(dc, look_.ink);
    ::DrawTextW(dc, notice_text_.c_str(),
                static_cast<int>(notice_text_.size()), &n,
                DT_WORDBREAK | DT_LEFT | DT_NOPREFIX);
  }
  if (BarShown()) DrawBar(dc);
  if (visible_.empty()) {
    if (!search_query_.empty() && SearchShown()) {
      RECT r = SlotRect(0);
      ::SelectObject(dc, font_small_);
      ::SetTextColor(dc, look_.sub);
      ::DrawTextW(dc, L"見つかりませんでした", -1, &r,
                  DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_NOPREFIX);
    } else {
      DrawHint(dc);
    }
    return;
  }
  const RECT body = BodyRect();
  const int saved = ::SaveDC(dc);
  ::IntersectClipRect(dc, body.left, body.top, body.right + 1,
                      body.bottom + 1);
  for (int slot = 0; slot < static_cast<int>(visible_.size()); ++slot) {
    const RECT r = SlotRect(slot);
    if (r.bottom < body.top || r.top > body.bottom) continue;
    DrawCard(dc, slot);
  }
  DrawFill(dc);
  ::RestoreDC(dc, saved);
  // A thin bar on the right when the cards scroll.
  const int max_scroll = MaxScroll();
  if (max_scroll > 0) {
    const int track = body.bottom - body.top;
    const int content = track + max_scroll;
    const int bar = std::max(S(16), track * track / std::max(1, content));
    const int top =
        body.top + (track - bar) * scroll_ / std::max(1, max_scroll);
    const RECT r = {w - S(6), top, w - S(3), top + bar};
    DrawRound(dc, r, std::max(1, S(1)), look_.faint, look_.faint);
  }
}

HBITMAP CopyShelf::RenderPanelBitmap(int w, int h) {
  if (w <= 0 || h <= 0) return nullptr;
  HDC screen = ::GetDC(nullptr);
  HDC mem = ::CreateCompatibleDC(screen);
  HBITMAP bmp = ::CreateCompatibleBitmap(screen, w, h);
  ::ReleaseDC(nullptr, screen);
  if (mem == nullptr || bmp == nullptr) {
    if (bmp != nullptr) ::DeleteObject(bmp);
    if (mem != nullptr) ::DeleteDC(mem);
    return nullptr;
  }
  HGDIOBJ old_bmp = ::SelectObject(mem, bmp);
  HGDIOBJ old_font = ::SelectObject(mem, font_);
  DrawPanelContent(mem, w, h);
  ::SelectObject(mem, old_font);
  ::SelectObject(mem, old_bmp);
  ::DeleteDC(mem);
  return bmp;
}

void CopyShelf::PaintPanel(HDC dc) {
  RECT client = {};
  ::GetClientRect(panel_, &client);
  const int cw = client.right - client.left;
  const int ch = client.bottom - client.top;
  if (cw <= 0 || ch <= 0) return;
  if (anim_ && anim_bitmap_ != nullptr) {
    // Opening or closing: the picture of the whole shelf, made smaller.
    HDC mem = ::CreateCompatibleDC(dc);
    HGDIOBJ old = ::SelectObject(mem, anim_bitmap_);
    ::SetStretchBltMode(dc, cw < anim_bitmap_w_ ? HALFTONE : COLORONCOLOR);
    ::SetBrushOrgEx(dc, 0, 0, nullptr);
    ::StretchBlt(dc, 0, 0, cw, ch, mem, 0, 0, anim_bitmap_w_, anim_bitmap_h_,
                 SRCCOPY);
    ::SelectObject(mem, old);
    ::DeleteDC(mem);
    return;
  }
  HBITMAP bmp = RenderPanelBitmap(PanelWidth(), PanelHeight());
  if (bmp == nullptr) return;
  HDC mem = ::CreateCompatibleDC(dc);
  HGDIOBJ old = ::SelectObject(mem, bmp);
  ::BitBlt(dc, 0, 0, PanelWidth(), PanelHeight(), mem, 0, 0, SRCCOPY);
  ::SelectObject(mem, old);
  ::DeleteDC(mem);
  ::DeleteObject(bmp);
}

void CopyShelf::PaintHandle(HDC dc) {
  const int w = handle_rect_.right - handle_rect_.left;
  const int h = handle_rect_.bottom - handle_rect_.top;
  if (w <= 0 || h <= 0) return;
  HDC mem = ::CreateCompatibleDC(dc);
  HBITMAP bmp = ::CreateCompatibleBitmap(dc, w, h);
  HGDIOBJ old_bmp = ::SelectObject(mem, bmp);
  COLORREF color = model_.empty() ? look_.handle_empty : look_.handle_rest;
  const uint64_t now = ::GetTickCount64();
  if (glow_until_ > now) {
    // A soft pulse after something arrived without opening the shelf.
    const double t = static_cast<double>(glow_until_ - now) / kGlowMs;
    color = Blend(look_.handle_rest, kGlow, t);
  }
  if (handle_hover_ || open_ || moving_ || drag_over_) {
    color = look_.accent_fill;
  }
  RECT all = {0, 0, w, h};
  HBRUSH brush = ::CreateSolidBrush(color);
  ::FillRect(mem, &all, brush);
  ::DeleteObject(brush);
  if (!model_.empty()) {
    const std::wstring count = model_.size() > 9
                                   ? std::wstring(L"9+")
                                   : std::to_wstring(model_.size());
    ::SetBkMode(mem, TRANSPARENT);
    ::SetTextColor(mem, kWhite);
    HGDIOBJ old_font = ::SelectObject(mem, font_count_);
    ::DrawTextW(mem, count.c_str(), static_cast<int>(count.size()), &all,
                DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_NOPREFIX);
    ::SelectObject(mem, old_font);
  }
  ::BitBlt(dc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
  ::SelectObject(mem, old_bmp);
  ::DeleteObject(bmp);
  ::DeleteDC(mem);
}

// --- Tray and menus -------------------------------------------------------------------

HICON CopyShelf::MakeTrayIcon() const {
  const int size = std::max(16, ::GetSystemMetrics(SM_CXSMICON));
  BITMAPINFO bi = {};
  bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
  bi.bmiHeader.biWidth = size;
  bi.bmiHeader.biHeight = -size;
  bi.bmiHeader.biPlanes = 1;
  bi.bmiHeader.biBitCount = 32;
  bi.bmiHeader.biCompression = BI_RGB;
  void* bits = nullptr;
  HDC dc = ::GetDC(nullptr);
  HBITMAP color =
      ::CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
  ::ReleaseDC(nullptr, dc);
  if (color == nullptr || bits == nullptr) {
    if (color != nullptr) ::DeleteObject(color);
    return nullptr;
  }
  uint32_t* px = static_cast<uint32_t*>(bits);
  const double k = size / 64.0;
  const auto pbgra = [](int r, int g, int b, int a) {
    return (static_cast<uint32_t>(a) << 24) |
           (static_cast<uint32_t>(r * a / 255) << 16) |
           (static_cast<uint32_t>(g * a / 255) << 8) |
           static_cast<uint32_t>(b * a / 255);
  };
  for (int y = 0; y < size; ++y) {
    for (int x = 0; x < size; ++x) {
      uint32_t v = 0;
      // Blue rounded square with two white shelf boards.
      const double r = 14 * k;
      const double fx = x + 0.5, fy = y + 0.5;
      const double lo = 1.0, hi = size - 1.0;
      bool inside = fx >= lo && fx <= hi && fy >= lo && fy <= hi;
      if (inside) {
        const double cx = fx < lo + r ? lo + r : (fx > hi - r ? hi - r : fx);
        const double cy = fy < lo + r ? lo + r : (fy > hi - r ? hi - r : fy);
        const double dx = fx - cx, dy = fy - cy;
        inside = dx * dx + dy * dy <= r * r;
      }
      if (inside) {
        v = pbgra(0x2F, 0x5B, 0xEA, 255);
        if (fx >= 14 * k && fx <= 50 * k &&
            ((fy >= 20 * k && fy <= 27 * k) || (fy >= 38 * k && fy <= 45 * k))) {
          v = pbgra(255, 255, 255, 255);
        }
      }
      px[y * size + x] = v;
    }
  }
  HBITMAP mask = ::CreateBitmap(size, size, 1, 1, nullptr);
  ICONINFO ii = {};
  ii.fIcon = TRUE;
  ii.hbmColor = color;
  ii.hbmMask = mask;
  HICON icon = ::CreateIconIndirect(&ii);
  ::DeleteObject(color);
  if (mask != nullptr) ::DeleteObject(mask);
  return icon;
}

void CopyShelf::AddTrayIcon() {
  if (tray_added_ || host_ == nullptr) return;
  NOTIFYICONDATAW nid = {};
  nid.cbSize = sizeof(nid);
  nid.hWnd = host_;
  nid.uID = kTrayId;
  nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
  nid.uCallbackMessage = kTrayMessage;
  HICON icon = MakeTrayIcon();
  nid.hIcon = icon != nullptr ? icon : ::LoadIconW(nullptr, IDI_APPLICATION);
  wcsncpy_s(nid.szTip, kShelfTitle, _TRUNCATE);
  tray_added_ = ::Shell_NotifyIconW(NIM_ADD, &nid) != FALSE;
  if (icon != nullptr) ::DestroyIcon(icon);  // the shell keeps a copy
}

void CopyShelf::RemoveTrayIcon() {
  if (!tray_added_ || host_ == nullptr) return;
  NOTIFYICONDATAW nid = {};
  nid.cbSize = sizeof(nid);
  nid.hWnd = host_;
  nid.uID = kTrayId;
  ::Shell_NotifyIconW(NIM_DELETE, &nid);
  tray_added_ = false;
}

void CopyShelf::OpenSettings() {
  Process::SpawnMozcProcess(kMozcTool,
                            "--mode=config_dialog --config_tab=run_with_you");
}

// Shows |menu| at the mouse and returns the chosen command (0: none).
UINT CopyShelf::TrackMenu(HMENU menu) {
  // The menu needs the foreground to close when the user clicks elsewhere;
  // give it back to the window that had it afterwards.
  const HWND previous = ::GetForegroundWindow();
  ::SetForegroundWindow(host_);
  POINT pt;
  ::GetCursorPos(&pt);
  menu_open_ = true;
  const UINT cmd = static_cast<UINT>(::TrackPopupMenuEx(
      menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON, pt.x, pt.y, host_,
      nullptr));
  menu_open_ = false;
  ::PostMessageW(host_, WM_NULL, 0, 0);
  if (previous != nullptr && previous != host_ && ::IsWindow(previous) &&
      cmd != kCmdSettings) {
    ::SetForegroundWindow(previous);
  }
  return cmd;
}

void CopyShelf::ShowMenu(bool from_tray) {
  HMENU menu = ::CreatePopupMenu();
  if (menu == nullptr) return;
  const auto add = [menu](UINT id, const wchar_t* text, bool checked,
                          bool enabled) {
    UINT flags = MF_STRING;
    if (checked) flags |= MF_CHECKED;
    if (!enabled) flags |= MF_GRAYED;
    ::AppendMenuW(menu, flags, id, text);
  };
  if (from_tray) {
    add(kCmdOpen, L"コピー棚を開く", false, true);
    ::AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
  }
  add(kCmdKeepOpen, L"棚を画面に留める", place_.open_pinned, enabled_);
  add(kCmdStayClosed, L"コピーしたときに棚を開かない", stay_closed_, enabled_);
  add(kCmdClickOnly, L"マウスが触れただけでは棚を開かない", click_only_,
      enabled_);
  add(kCmdHome, L"元の場所（右下）に戻す", false,
      place_.has_position || place_.has_panel_pos || place_.has_panel_size);
  // Pinned cards stay (they are closed one by one with 消す).
  const size_t pinned_count = model_.PinnedCount();
  add(kCmdCloseAll,
      pinned_count == 0 ? L"カードをすべて閉じる" : L"留めていないカードを閉じる",
      false, model_.size() > pinned_count);
  ::AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
  add(kCmdHideHandle, L"青いボタンをしばらく隠す", false,
      enabled_ && !HandleHidden());
  add(kCmdToggle, L"コピー棚を使う", enabled_, true);
  add(kCmdSettings, L"設定を開く…", false, true);

  const UINT cmd = TrackMenu(menu);
  ::DestroyMenu(menu);

  switch (cmd) {
    case kCmdOpen:
      OpenPanel(OpenReason::kShow);
      break;
    case kCmdKeepOpen:
      place_.open_pinned = !place_.open_pinned;
      if (place_.open_pinned) {
        OpenPanel(OpenReason::kShow);
      } else {
        ClosePanel();
      }
      SavePlace();
      Layout();
      break;
    case kCmdStayClosed:
      stay_closed_ = !stay_closed_;
      SaveStayClosed(stay_closed_);
      break;
    case kCmdClickOnly:
      click_only_ = !click_only_;
      SaveClickOnly(click_only_);
      break;
    case kCmdHideHandle:
      HideHandleForNow();
      break;
    case kCmdHome: {
      // The handle back to the bottom right, and the shelf next to it at
      // its first size.
      const bool pinned = place_.open_pinned;
      place_ = ShelfPlace();
      place_.open_pinned = pinned;
      scroll_ = 0;
      SavePlace();
      Layout();
      break;
    }
    case kCmdCloseAll:
      EndEdit(false, /*relayout=*/false);
      DeleteDragFiles(DragFolderPath(), 0);
      model_.ClearUnpinned();
      AfterModelChange();
      break;
    case kCmdToggle: {
      const bool enable = !enabled_;
      SaveEnabled(enable);
      ApplyEnabled(enable);
      ApplyDownloads(enable && downloads_);
      if (enable) OpenPanel(OpenReason::kShow);
      break;
    }
    case kCmdSettings:
      OpenSettings();
      break;
    default:
      break;
  }
  UpdateTickTimer();
}

// "青いボタンをしばらく隠す": the handle and the shelf go away until the next
// copy, or until the shelf is opened on purpose (the language bar's
// 「コピー棚」, the tray). A shelf "pinned open" comes back with the handle.
void CopyShelf::HideHandleForNow() {
  if (!enabled_) return;
  hidden_by_user_ = true;
  handle_hover_ = false;
  handle_down_ = false;
  if (moving_) FinishMove();
  if (::GetCapture() == handle_) ::ReleaseCapture();
  EndPanelDrag();
  ClosePanel();  // ends an edit; Layout() hides both windows
  StartFade();
}

// The right-click menu of a card: what the pins and the × on the card used
// to do.
void CopyShelf::ShowCardMenu(uint64_t id) {
  const ShelfCard* card = model_.Find(id);
  if (card == nullptr) return;
  HMENU menu = ::CreatePopupMenu();
  if (menu == nullptr) return;
  const auto add = [menu](UINT cmd, const wchar_t* text, bool enabled) {
    ::AppendMenuW(menu, MF_STRING | (enabled ? 0 : MF_GRAYED), cmd, text);
  };
  add(kCmdCardCopy, L"コピーする", true);
  if (CanEdit(*card)) add(kCmdCardEdit, L"書き換える", true);
  ::AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
  add(kCmdCardPin, card->pinned ? L"留めるのをやめる" : L"この棚に留める",
      true);
  if (templates_on_ && card->kind == CardKind::kText) {
    add(kCmdCardTemplate,
        card->is_template ? L"定型文をやめる" : L"定型文にする", true);
  }
  ::AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
  add(kCmdCardRemove, L"消す", true);

  hover_id_ = id;
  hover_part_ = Part::kNone;
  ::InvalidateRect(panel_, nullptr, FALSE);
  const UINT cmd = TrackMenu(menu);
  ::DestroyMenu(menu);
  // The card may have gone while the menu was open (pushed out by a copy).
  if (model_.Find(id) != nullptr) {
    switch (cmd) {
      case kCmdCardCopy:
        ActivateCard(id);
        break;
      case kCmdCardEdit:
        StartEdit(id, nullptr);
        break;
      case kCmdCardPin:
        TogglePin(id);
        break;
      case kCmdCardTemplate:
        ToggleTemplate(id);
        break;
      case kCmdCardRemove:
        RemoveCard(id);
        break;
      default:
        break;
    }
  }
  if (open_ && retract_at_ != 0) {
    retract_at_ = std::max(retract_at_, ::GetTickCount64() + kLeaveDelayMs);
  }
  UpdateTickTimer();
}

// --- Tooltip of the pins ---------------------------------------------------------------

void CopyShelf::CreateTip() {
  INITCOMMONCONTROLSEX icc = {static_cast<DWORD>(sizeof(icc)),
                              ICC_BAR_CLASSES};
  ::InitCommonControlsEx(&icc);
  // TTS_ALWAYSTIP: the shelf is never the active window.
  tip_ = ::CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, TOOLTIPS_CLASSW,
                           nullptr, WS_POPUP | TTS_NOPREFIX | TTS_ALWAYSTIP,
                           CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
                           CW_USEDEFAULT, panel_, nullptr,
                           ::GetModuleHandleW(nullptr), nullptr);
  if (tip_ == nullptr) return;
  // One tool, moved over the pin under the mouse (no rectangle: no tip).
  TOOLINFOW ti = {};
  ti.cbSize = TTTOOLINFOW_V2_SIZE;
  ti.hwnd = panel_;
  ti.uId = 1;
  ti.lpszText = const_cast<wchar_t*>(L"");
  if (!::SendMessageW(tip_, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&ti))) {
    ::DestroyWindow(tip_);
    tip_ = nullptr;
    return;
  }
  ::SendMessageW(tip_, TTM_SETMAXTIPWIDTH, 0, 400);
  ::SendMessageW(tip_, TTM_SETDELAYTIME, TTDT_INITIAL, 400);
}

void CopyShelf::UpdateTip() {
  if (tip_ == nullptr) return;
  uint64_t id = 0;
  Part part = Part::kNone;
  RECT rect = {0, 0, 0, 0};
  std::wstring text;
  const ShelfCard* card = hover_id_ != 0 ? model_.Find(hover_id_) : nullptr;
  const int slot = card != nullptr ? SlotOfId(card->id) : -1;
  if (slot >= 0 && !anim_ && edit_ == nullptr &&
      hover_part_ == Part::kPin) {
    id = card->id;
    part = hover_part_;
    rect = PinRect(slot);
    text = card->pinned ? L"留めるのをやめる"
                        : L"この棚に留める（再起動しても残ります）";
  }
  if (id == tip_id_ && part == tip_part_ && text == tip_text_ &&
      ::EqualRect(&rect, &tip_rect_)) {
    return;
  }
  tip_id_ = id;
  tip_part_ = part;
  tip_text_ = text;
  tip_rect_ = rect;
  ::SendMessageW(tip_, TTM_POP, 0, 0);
  TOOLINFOW ti = {};
  ti.cbSize = TTTOOLINFOW_V2_SIZE;
  ti.hwnd = panel_;
  ti.uId = 1;
  ti.rect = rect;
  ::SendMessageW(tip_, TTM_NEWTOOLRECTW, 0, reinterpret_cast<LPARAM>(&ti));
  ti.lpszText = const_cast<wchar_t*>(tip_text_.c_str());
  ::SendMessageW(tip_, TTM_UPDATETIPTEXTW, 0, reinterpret_cast<LPARAM>(&ti));
}

void CopyShelf::HideTip() {
  if (tip_ != nullptr) ::SendMessageW(tip_, TTM_POP, 0, 0);
}

void CopyShelf::RelayToTip(UINT msg, WPARAM wp, LPARAM lp) {
  if (tip_ == nullptr) return;
  MSG m = {};
  m.hwnd = panel_;
  m.message = msg;
  m.wParam = wp;
  m.lParam = lp;
  m.time = static_cast<DWORD>(::GetMessageTime());
  ::GetCursorPos(&m.pt);
  ::SendMessageW(tip_, TTM_RELAYEVENT, 0, reinterpret_cast<LPARAM>(&m));
}

// --- Round 16: keyboard for the shelf's own boxes -------------------------------

void CopyShelf::SubclassEdit(HWND edit) {
  if (edit == nullptr) return;
  const WNDPROC old = reinterpret_cast<WNDPROC>(::SetWindowLongPtrW(
      edit, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&CopyShelf::EditProc)));
  // Every EDIT box has the same class procedure.
  if (edit_class_proc_ == nullptr) edit_class_proc_ = old;
}

HWND CopyShelf::ForegroundToReturnTo() const {
  const HWND fg = ::GetForegroundWindow();
  if (fg == nullptr || fg == panel_ || fg == host_) return kb_prev_foreground_;
  return fg;
}

bool CopyShelf::HasKeyboardChild() const {
  return search_focused_ || fill_id_ != 0;
}

void CopyShelf::TakeKeyboard() {
  if (panel_ == nullptr) return;
  const HWND fg = ::GetForegroundWindow();
  if (fg != nullptr && fg != panel_ && fg != host_) kb_prev_foreground_ = fg;
  const LONG_PTR ex = ::GetWindowLongPtrW(panel_, GWL_EXSTYLE);
  ::SetWindowLongPtrW(panel_, GWL_EXSTYLE, ex & ~WS_EX_NOACTIVATE);
  if (fg != panel_) ::SetForegroundWindow(panel_);
  StartFade();
  UpdateTickTimer();
}

void CopyShelf::ReleaseKeyboard(bool give_back) {
  if (panel_ == nullptr) return;
  const bool had_foreground = ::GetForegroundWindow() == panel_;
  if (edit_ == nullptr && fill_id_ == 0) {
    const LONG_PTR ex = ::GetWindowLongPtrW(panel_, GWL_EXSTYLE);
    ::SetWindowLongPtrW(panel_, GWL_EXSTYLE, ex | WS_EX_NOACTIVATE);
  }
  const HWND previous = kb_prev_foreground_;
  if (give_back) {
    kb_prev_foreground_ = nullptr;
    if (had_foreground && previous != nullptr && previous != panel_ &&
        ::IsWindow(previous)) {
      ::SetForegroundWindow(previous);
    }
  }
  if (open_ && retract_at_ != 0) {
    retract_at_ = std::max(retract_at_, ::GetTickCount64() + kLeaveDelayMs);
  }
  UpdateTickTimer();
}

// --- Round 16: search box -----------------------------------------------------

RECT CopyShelf::SearchRect() const {
  const int pad = S(8);
  const int top = pad + S(kHeaderH);
  return RECT{pad, top, PanelWidth() - pad, top + S(kSearchH)};
}

RECT CopyShelf::SearchClearRect() const {
  const RECT r = SearchRect();
  const int size = r.bottom - r.top;
  return RECT{r.right - size, r.top, r.right, r.bottom};
}

RECT CopyShelf::SearchEditRect() const {
  const RECT r = SearchRect();
  const int h = std::min<int>(S(18), r.bottom - r.top);
  const int top = r.top + (r.bottom - r.top - h) / 2;
  return RECT{r.left + S(28), top,
              std::max<LONG>(r.left + S(28), SearchClearRect().left - S(2)),
              top + h};
}

void CopyShelf::OnSearchChanged() {
  if (search_edit_ == nullptr) return;
  std::wstring text;
  const int n = ::GetWindowTextLengthW(search_edit_);
  if (n > 0) {
    text.resize(static_cast<size_t>(n) + 1);
    const int got = ::GetWindowTextW(search_edit_, text.data(), n + 1);
    text.resize(static_cast<size_t>(std::max(0, got)));
  }
  // The gray "検索" comes and goes with the text.
  ::InvalidateRect(search_edit_, nullptr, TRUE);
  if (text == search_query_) return;
  search_query_ = text;
  scroll_ = 0;
  Layout();
}

void CopyShelf::ClearSearch() {
  search_query_.clear();
  if (search_edit_ != nullptr && ::GetWindowTextLengthW(search_edit_) > 0) {
    ::SetWindowTextW(search_edit_, L"");  // EN_CHANGE: nothing left to do
  }
  if (search_edit_ != nullptr) ::InvalidateRect(search_edit_, nullptr, TRUE);
  scroll_ = 0;
  Layout();
}

void CopyShelf::DrawSearch(HDC dc) {
  const RECT r = SearchRect();
  DrawRound(dc, r, S(7), look_.card,
            search_focused_ ? look_.accent : look_.line);
  // A magnifier: a ring and a short handle.
  {
    const int unit = std::max(1, S(1));
    const int d = S(10);
    const int cx = r.left + S(10);
    const int cy = r.top + (r.bottom - r.top - d) / 2 - unit;
    HPEN pen = ::CreatePen(PS_SOLID, std::max(1, unit + unit / 2), look_.sub);
    HGDIOBJ old_pen = ::SelectObject(dc, pen);
    HGDIOBJ old_brush = ::SelectObject(dc, ::GetStockObject(NULL_BRUSH));
    ::Ellipse(dc, cx, cy, cx + d, cy + d);
    ::MoveToEx(dc, cx + d - S(2), cy + d - S(2), nullptr);
    ::LineTo(dc, cx + d + S(3), cy + d + S(3));
    ::SelectObject(dc, old_brush);
    ::SelectObject(dc, old_pen);
    ::DeleteObject(pen);
  }
  // Under the edit box (seen in the opening / closing picture only).
  RECT text = SearchEditRect();
  ::SelectObject(dc, font_);
  ::SetTextColor(dc, search_query_.empty() ? look_.sub : look_.ink);
  const std::wstring shown = search_query_.empty() ? L"検索" : search_query_;
  ::DrawTextW(dc, shown.c_str(), static_cast<int>(shown.size()), &text,
              DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS |
                  DT_NOPREFIX);
  if (!search_query_.empty()) {
    const RECT clear = SearchClearRect();
    const bool hot = hover_part_ == Part::kSearchClear;
    DrawCross(dc, clear, S(4), std::max(1, S(1) + S(1) / 2),
              hot ? look_.accent : look_.sub);
  }
}

// --- Round 16: messages on the shelf --------------------------------------------

void CopyShelf::ShowNotice(const std::wstring& text, uint64_t ms) {
  notice_text_ = text;
  if (text.empty() || host_ == nullptr) {
    if (host_ != nullptr) ::KillTimer(host_, kTimerNotice);
  } else {
    ::SetTimer(host_, kTimerNotice, static_cast<UINT>(ms), nullptr);
  }
  Layout();
}

int CopyShelf::MeasureNotice(int width) const {
  if (notice_text_.empty() || font_small_ == nullptr) return 0;
  const int inner = std::max(S(40), width - S(24));
  HDC dc = ::GetDC(nullptr);
  HGDIOBJ old = ::SelectObject(dc, font_small_);
  RECT r = {0, 0, inner, 0};
  ::DrawTextW(dc, notice_text_.c_str(), static_cast<int>(notice_text_.size()),
              &r, DT_WORDBREAK | DT_CALCRECT | DT_NOPREFIX);
  ::SelectObject(dc, old);
  ::ReleaseDC(nullptr, dc);
  return static_cast<int>(r.bottom - r.top) + S(16);
}

RECT CopyShelf::NoticeRect() const {
  const int pad = S(8);
  int top = pad + S(kHeaderH);
  if (SearchShown()) top += S(kSearchH) + S(kSearchGap);
  return RECT{pad, top, PanelWidth() - pad, top + notice_h_};
}

// --- Round 16: 「画面から取る」 ------------------------------------------------

RECT CopyShelf::HeaderCaptureRect() const {
  if (!screen_text_on_) return RECT{0, 0, 0, 0};
  const RECT h = HeaderRect();
  const RECT close = HeaderCloseRect();
  const int bh = std::min<int>(S(26), h.bottom - h.top);
  const int top = h.top + (h.bottom - h.top - bh) / 2;
  const int right = close.left - S(6);
  const int left = std::max<int>(h.left + S(40), right - S(kCaptureW));
  if (right - left < S(60)) return RECT{0, 0, 0, 0};
  return RECT{left, top, right, top + bh};
}

void CopyShelf::StartScreenCapture() {
  if (capture_ || capture_reading_ || panel_ == nullptr) return;
  // Known already: this PC cannot read text (no need to drag first).
  if (ocr_.availability() == 0) {
    ShowNotice(kOcrUnavailableText, kLongNoticeMs);
    return;
  }
  EndEdit(true, /*relayout=*/false);
  CloseFill(false);
  if (search_focused_) ReleaseKeyboard(false);
  EndPanelDrag();
  HideTip();
  down_id_ = 0;
  down_part_ = Part::kNone;
  if (::GetCapture() == panel_) ::ReleaseCapture();
  // The shelf and the handle go away first (they must not be in the
  // picture).
  capture_ = true;
  StopPanelAnim(false);
  panel_alpha_ = 0;
  handle_alpha_ = 0;
  ::SetLayeredWindowAttributes(panel_, 0, 0, LWA_ALPHA);
  ::SetLayeredWindowAttributes(handle_, 0, 0, LWA_ALPHA);
  ::ShowWindow(panel_, SW_HIDE);
  ::ShowWindow(handle_, SW_HIDE);
  // Give the screen a moment to redraw without them.
  ::GdiFlush();
  ::Sleep(150);

  const int vx = ::GetSystemMetrics(SM_XVIRTUALSCREEN);
  const int vy = ::GetSystemMetrics(SM_YVIRTUALSCREEN);
  const int vw = ::GetSystemMetrics(SM_CXVIRTUALSCREEN);
  const int vh = ::GetSystemMetrics(SM_CYVIRTUALSCREEN);
  bool ok = vw > 0 && vh > 0;
  if (ok) {
    BITMAPINFO bi = {};
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth = vw;
    bi.bmiHeader.biHeight = -vh;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    capture_bitmap_ = ::CreateDIBSection(nullptr, &bi, DIB_RGB_COLORS,
                                         &capture_bits_, nullptr, 0);
    ok = capture_bitmap_ != nullptr && capture_bits_ != nullptr;
  }
  if (ok) {
    HDC screen = ::GetDC(nullptr);
    HDC mem = ::CreateCompatibleDC(screen);
    HGDIOBJ old = ::SelectObject(mem, capture_bitmap_);
    ok = ::BitBlt(mem, 0, 0, vw, vh, screen, vx, vy, SRCCOPY | CAPTUREBLT) !=
         FALSE;
    ::GdiFlush();
    ::SelectObject(mem, old);
    ::DeleteDC(mem);
    ::ReleaseDC(nullptr, screen);
  }
  if (!ok) {
    EndScreenCapture();
    OpenPanel(OpenReason::kShow);
    return;
  }
  capture_w_ = vw;
  capture_h_ = vh;
  capture_origin_ = POINT{vx, vy};
  selecting_ = false;

  // The instruction near the top center of the monitor under the mouse.
  {
    POINT cursor = {vx, vy};
    ::GetCursorPos(&cursor);
    MONITORINFO mi = {};
    mi.cbSize = sizeof(mi);
    RECT mon = {vx, vy, vx + vw, vy + vh};
    if (::GetMonitorInfoW(::MonitorFromPoint(cursor, MONITOR_DEFAULTTONEAREST),
                          &mi)) {
      mon = mi.rcMonitor;
    }
    const wchar_t* label =
        L"文字を読み取る範囲をドラッグしてください（Esc でやめる）";
    HDC dc = ::GetDC(nullptr);
    HGDIOBJ old = ::SelectObject(dc, font_);
    RECT m = {0, 0, 0, 0};
    ::DrawTextW(dc, label, -1, &m, DT_SINGLELINE | DT_CALCRECT | DT_NOPREFIX);
    ::SelectObject(dc, old);
    ::ReleaseDC(nullptr, dc);
    const int w = static_cast<int>(m.right - m.left) + S(32);
    const int h = static_cast<int>(m.bottom - m.top) + S(18);
    const int cx = (mon.left + mon.right) / 2 - vx;
    const int top = mon.top - vy + S(24);
    capture_label_ = RECT{cx - w / 2, top, cx - w / 2 + w, top + h};
  }

  overlay_ = ::CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, kOverlayClass,
                               kShelfTitle, WS_POPUP, vx, vy, vw, vh, nullptr,
                               nullptr, ::GetModuleHandleW(nullptr), nullptr);
  if (overlay_ == nullptr) {
    EndScreenCapture();
    OpenPanel(OpenReason::kShow);
    return;
  }
  ::ShowWindow(overlay_, SW_SHOW);
  ::UpdateWindow(overlay_);
  ::SetForegroundWindow(overlay_);
  ::SetFocus(overlay_);
  UpdateEscHotKey();
}

RECT CopyShelf::OverlaySelection() const {
  RECT r = {std::min(sel_from_.x, sel_to_.x), std::min(sel_from_.y, sel_to_.y),
            std::max(sel_from_.x, sel_to_.x), std::max(sel_from_.y, sel_to_.y)};
  r.left = std::clamp<LONG>(r.left, 0, capture_w_);
  r.right = std::clamp<LONG>(r.right, 0, capture_w_);
  r.top = std::clamp<LONG>(r.top, 0, capture_h_);
  r.bottom = std::clamp<LONG>(r.bottom, 0, capture_h_);
  return r;
}

void CopyShelf::PaintOverlay(HDC dc, const RECT& paint) {
  const int w = paint.right - paint.left;
  const int h = paint.bottom - paint.top;
  if (w <= 0 || h <= 0 || capture_bitmap_ == nullptr) return;
  HDC mem = ::CreateCompatibleDC(dc);
  HBITMAP bmp = ::CreateCompatibleBitmap(dc, w, h);
  HDC src = ::CreateCompatibleDC(dc);
  if (mem == nullptr || bmp == nullptr || src == nullptr) {
    if (bmp != nullptr) ::DeleteObject(bmp);
    if (mem != nullptr) ::DeleteDC(mem);
    if (src != nullptr) ::DeleteDC(src);
    return;
  }
  HGDIOBJ old_bmp = ::SelectObject(mem, bmp);
  HGDIOBJ old_src = ::SelectObject(src, capture_bitmap_);
  ::BitBlt(mem, 0, 0, w, h, src, paint.left, paint.top, SRCCOPY);
  // Dimmed: black at about 45% over it.
  {
    HDC black = ::CreateCompatibleDC(dc);
    HBITMAP one = ::CreateCompatibleBitmap(dc, 1, 1);
    if (black != nullptr && one != nullptr) {
      HGDIOBJ old_one = ::SelectObject(black, one);
      ::SetPixel(black, 0, 0, RGB(0, 0, 0));
      BLENDFUNCTION blend = {AC_SRC_OVER, 0, 115, 0};
      ::AlphaBlend(mem, 0, 0, w, h, black, 0, 0, 1, 1, blend);
      ::SelectObject(black, old_one);
    }
    if (one != nullptr) ::DeleteObject(one);
    if (black != nullptr) ::DeleteDC(black);
  }
  const RECT sel = OverlaySelection();
  if (selecting_ && sel.right > sel.left && sel.bottom > sel.top) {
    RECT in = {};
    if (::IntersectRect(&in, &sel, &paint)) {
      ::BitBlt(mem, in.left - paint.left, in.top - paint.top,
               in.right - in.left, in.bottom - in.top, src, in.left, in.top,
               SRCCOPY);
    }
    HPEN pen = ::CreatePen(PS_SOLID, std::max(1, S(2)), kGlow);
    HGDIOBJ old_pen = ::SelectObject(mem, pen);
    HGDIOBJ old_brush = ::SelectObject(mem, ::GetStockObject(NULL_BRUSH));
    ::Rectangle(mem, sel.left - paint.left, sel.top - paint.top,
                sel.right - paint.left + 1, sel.bottom - paint.top + 1);
    ::SelectObject(mem, old_brush);
    ::SelectObject(mem, old_pen);
    ::DeleteObject(pen);
  }
  RECT label = capture_label_;
  RECT dummy = {};
  if (!selecting_ && ::IntersectRect(&dummy, &label, &paint)) {
    ::OffsetRect(&label, -paint.left, -paint.top);
    DrawRound(mem, label, S(8), look_.card, look_.card);
    ::SetBkMode(mem, TRANSPARENT);
    ::SetTextColor(mem, look_.ink);
    HGDIOBJ old_font = ::SelectObject(mem, font_);
    ::DrawTextW(mem,
                L"文字を読み取る範囲をドラッグしてください（Esc でやめる）",
                -1, &label,
                DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_NOPREFIX);
    ::SelectObject(mem, old_font);
  }
  ::BitBlt(dc, paint.left, paint.top, w, h, mem, 0, 0, SRCCOPY);
  ::SelectObject(src, old_src);
  ::SelectObject(mem, old_bmp);
  ::DeleteDC(src);
  ::DeleteObject(bmp);
  ::DeleteDC(mem);
}

void CopyShelf::FinishScreenCapture(const RECT& area) {
  const RECT r = area;
  const int w = r.right - r.left;
  const int h = r.bottom - r.top;
  if (capture_bits_ == nullptr || w <= 0 || h <= 0) {
    CancelScreenCapture();
    return;
  }
  OcrJob job;
  job.screen = true;
  job.width = w;
  job.height = h;
  job.pixels.resize(static_cast<size_t>(w) * h * 4);
  const uint8_t* bits = static_cast<const uint8_t*>(capture_bits_);
  for (int y = 0; y < h; ++y) {
    std::memcpy(job.pixels.data() + static_cast<size_t>(y) * w * 4,
                bits + (static_cast<size_t>(r.top + y) * capture_w_ + r.left) *
                           4,
                static_cast<size_t>(w) * 4);
  }
  EndScreenCapture();
  capture_reading_ = true;
  ocr_.Add(std::move(job));
  // Read on the OCR thread; the shelf is back meanwhile.
  notice_text_ = L"文字を読み取っています…";
  ::SetTimer(host_, kTimerNotice, 30000, nullptr);
  OpenPanel(OpenReason::kShow);
}

void CopyShelf::CancelScreenCapture() {
  if (!capture_) return;
  EndScreenCapture();
  OpenPanel(OpenReason::kShow);
}

void CopyShelf::EndScreenCapture() {
  selecting_ = false;
  const HWND overlay = overlay_;
  overlay_ = nullptr;  // its last messages are no longer ours
  if (overlay != nullptr) {
    if (::GetCapture() == overlay) ::ReleaseCapture();
    ::DestroyWindow(overlay);
  }
  if (capture_bitmap_ != nullptr) ::DeleteObject(capture_bitmap_);
  capture_bitmap_ = nullptr;
  capture_bits_ = nullptr;
  capture_w_ = capture_h_ = 0;
  capture_ = false;
}

void CopyShelf::OnOcrDone(OcrDone* raw) {
  std::unique_ptr<OcrDone> done(raw);
  if (done == nullptr) return;
  if (done->screen) {
    if (!capture_reading_) return;
    capture_reading_ = false;
    if (done->status == OcrStatus::kUnavailable) {
      ShowNotice(kOcrUnavailableText, kLongNoticeMs);
      return;
    }
    const std::wstring text = done->status == OcrStatus::kOk
                                  ? JoinOcrLines(done->lines)
                                  : std::wstring();
    if (text.empty()) {
      ShowNotice(kNoTextFoundText, kNoticeMs);
      return;
    }
    notice_text_.clear();
    ::KillTimer(host_, kTimerNotice);
    // On the clipboard as the shelf's own copy (not added twice), and on
    // the shelf on top.
    const bool copied = PutOnClipboard(TextItems(text));
    uint64_t id = 0;
    if (enabled_) {
      id = model_.AddText(text, ::GetTickCount64(), NowSeconds());
      if (!search_query_.empty()) {
        search_query_.clear();
        if (search_edit_ != nullptr) ::SetWindowTextW(search_edit_, L"");
      }
      AfterModelChange();
    }
    OpenPanel(OpenReason::kShow);
    scroll_ = 0;
    if (id != 0) {
      Flash(id, copied ? L"コピーしました" : L"コピーできませんでした",
            copied);
    } else {
      ShowNotice(copied ? L"コピーしました" : L"コピーできませんでした",
                 kNoticeMs);
    }
    return;
  }
  // A picture card's text, for the search box.
  if (done->id == ocr_image_id_) ocr_image_id_ = 0;
  if (done->status == OcrStatus::kOk &&
      model_.SetImageText(done->id, JoinOcrLines(done->lines))) {
    AfterModelChange();  // saves a pinned card's text, reads the next one
  } else {
    QueueImageTexts();
  }
}

void CopyShelf::QueueImageTexts() {
  if (!search_on_ || !enabled_ || ocr_image_id_ != 0 ||
      ocr_.availability() == 0) {
    return;
  }
  for (const uint64_t id : model_.IdsNewestFirst()) {
    const ShelfCard* card = model_.Find(id);
    if (card == nullptr || card->kind != CardKind::kImage ||
        card->image_text_done) {
      continue;
    }
    if (std::find(ocr_tried_.begin(), ocr_tried_.end(), id) !=
        ocr_tried_.end()) {
      continue;
    }
    ocr_tried_.push_back(id);
    OcrJob job;
    job.id = id;
    job.dib = card->image;  // one copy at a time
    ocr_image_id_ = id;
    ocr_.Add(std::move(job));
    return;
  }
}

// --- Round 16: まとめて貼る ----------------------------------------------------

bool CopyShelf::Selectable(const ShelfCard& card) const {
  return multi_paste_on_ && card.kind == CardKind::kText;
}

bool CopyShelf::IsSelected(uint64_t id) const {
  return std::find(selected_.begin(), selected_.end(), id) != selected_.end();
}

void CopyShelf::ToggleSelect(uint64_t id) {
  const ShelfCard* card = model_.Find(id);
  if (card == nullptr || !Selectable(*card)) return;
  const auto it = std::find(selected_.begin(), selected_.end(), id);
  if (it != selected_.end()) {
    selected_.erase(it);
  } else {
    selected_.push_back(id);
  }
  select_anchor_ = id;
  UpdateEscHotKey();
  Layout();
}

// Shift+click: every text card between the last one clicked and this one,
// in the order they are shown.
void CopyShelf::SelectRange(uint64_t id) {
  const int to = SlotOfId(id);
  const int from = select_anchor_ != 0 ? SlotOfId(select_anchor_) : -1;
  if (from < 0 || to < 0) {
    ToggleSelect(id);
    return;
  }
  const int step = to >= from ? 1 : -1;
  for (int slot = from;; slot += step) {
    const ShelfCard* card = CardAtSlot(slot);
    if (card != nullptr && Selectable(*card) && !IsSelected(card->id)) {
      selected_.push_back(card->id);
    }
    if (slot == to) break;
  }
  select_anchor_ = id;
  UpdateEscHotKey();
  Layout();
}

void CopyShelf::ClearSelection() {
  if (selected_.empty() && select_anchor_ == 0) return;
  selected_.clear();
  select_anchor_ = 0;
  UpdateEscHotKey();
  Layout();
}

void CopyShelf::PasteSelected() {
  std::vector<std::wstring> texts;
  for (const uint64_t id : selected_) {
    const ShelfCard* card = model_.Find(id);
    if (card != nullptr && card->kind == CardKind::kText) {
      texts.push_back(card->text);
    }
  }
  if (texts.empty()) {
    ClearSelection();
    return;
  }
  // The shelf's own write: no new card.
  const bool ok = PutOnClipboard(TextItems(JoinForMultiPaste(texts)));
  const HWND fg = ::GetForegroundWindow();
  const bool shelf_has_keyboard =
      fg == nullptr || fg == panel_ || fg == host_;
  selected_.clear();
  select_anchor_ = 0;
  UpdateEscHotKey();
  if (!ok) {
    ShowNotice(L"コピーできませんでした", kNoticeMs);
    return;
  }
  if (shelf_has_keyboard) {
    // The shelf itself has the keyboard: only copied.
    ShowNotice(L"コピーしました", kNoticeMs);
    return;
  }
  Layout();
  // The app being written in still has the keyboard (the shelf does not
  // take it): paste there.
  INPUT in[4] = {};
  for (INPUT& i : in) i.type = INPUT_KEYBOARD;
  in[0].ki.wVk = VK_CONTROL;
  in[1].ki.wVk = 'V';
  in[2].ki.wVk = 'V';
  in[2].ki.dwFlags = KEYEVENTF_KEYUP;
  in[3].ki.wVk = VK_CONTROL;
  in[3].ki.dwFlags = KEYEVENTF_KEYUP;
  ::SendInput(4, in, sizeof(INPUT));
}

// Esc clears the chosen cards while the mouse is over the shelf (the shelf
// never has the keyboard then, so Esc is borrowed only for that time).
void CopyShelf::UpdateEscHotKey() {
  if (host_ == nullptr) return;
  const bool want = !selected_.empty() && !capture_ && edit_ == nullptr &&
                    fill_id_ == 0 && !search_focused_ && panel_ != nullptr &&
                    ::IsWindowVisible(panel_) && CursorOverShelf() &&
                    ::GetForegroundWindow() != panel_;
  if (want == esc_hotkey_) return;
  if (want) {
    esc_hotkey_ =
        ::RegisterHotKey(host_, kHotKeyEsc, MOD_NOREPEAT, VK_ESCAPE) != FALSE;
  } else {
    ::UnregisterHotKey(host_, kHotKeyEsc);
    esc_hotkey_ = false;
  }
}

RECT CopyShelf::CheckRect(int slot) const {
  const RECT r = SlotRect(slot);
  const int right = PinRect(slot).left;
  return RECT{right - S(kCheckW), r.top, right, r.bottom};
}

RECT CopyShelf::BarRect() const {
  const int pad = S(8);
  return RECT{pad, PanelHeight() - pad - S(kBarH) + S(6), PanelWidth() - pad,
              PanelHeight() - pad};
}

RECT CopyShelf::BarPasteRect() const {
  const RECT bar = BarRect();
  const int w = std::min<int>(S(176), (bar.right - bar.left) * 3 / 5);
  const int top = bar.top + S(4);
  return RECT{bar.left, top, bar.left + w, bar.bottom - S(2)};
}

RECT CopyShelf::BarClearRect() const {
  const RECT bar = BarRect();
  const RECT paste = BarPasteRect();
  return RECT{paste.right + S(6), paste.top,
              std::min<LONG>(bar.right, paste.right + S(6) + S(112)),
              paste.bottom};
}

void CopyShelf::DrawBar(HDC dc) {
  const RECT paste = BarPasteRect();
  const bool hot_paste = hover_part_ == Part::kBarPaste;
  const COLORREF fill = hot_paste ? Blend(look_.accent_fill, RGB(0, 0, 0), 0.15)
                                  : look_.accent_fill;
  DrawRound(dc, paste, S(6), fill, fill);
  const std::wstring label = L"まとめて貼る（" +
                             std::to_wstring(selected_.size()) + L"件）";
  RECT t = paste;
  ::SelectObject(dc, font_bold_);
  ::SetTextColor(dc, kWhite);
  ::DrawTextW(dc, label.c_str(), static_cast<int>(label.size()), &t,
              DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_END_ELLIPSIS |
                  DT_NOPREFIX);
  const RECT clear = BarClearRect();
  if (clear.right > clear.left) {
    const bool hot = hover_part_ == Part::kBarClear;
    if (hot) DrawRound(dc, clear, S(6), look_.hover, look_.hover);
    RECT c = clear;
    ::SelectObject(dc, font_small_);
    ::SetTextColor(dc, hot ? look_.accent : look_.ink);
    ::DrawTextW(dc, L"選択をやめる", -1, &c,
                DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_END_ELLIPSIS |
                    DT_NOPREFIX);
  }
}

// --- Round 16: 定型文 ----------------------------------------------------------

bool CopyShelf::NeedsFill(const ShelfCard& card) const {
  return templates_on_ && card.kind == CardKind::kText && card.is_template &&
         !TemplateBlankNames(card.text).empty();
}

void CopyShelf::ToggleTemplate(uint64_t id) {
  const ShelfCard* card = model_.Find(id);
  if (card == nullptr || card->kind != CardKind::kText) return;
  const bool on = !card->is_template;
  switch (model_.SetTemplate(id, on)) {
    case PinResult::kDone:
      break;
    case PinResult::kTooMany:
      Flash(id, L"留められるのは20件までです", false);
      return;
    default:
      return;
  }
  if (!on && fill_id_ == id) CloseFill(false);
  if (!SavePins(false)) {
    Flash(id, L"保存できませんでした（この棚には留めています）", false);
  } else {
    Flash(id, on ? L"定型文にしました" : L"定型文をやめました", true);
  }
  AfterModelChange();
}

int CopyShelf::FillHeight() const {
  const int n = static_cast<int>(fill_edits_.size());
  return S(10) + n * S(kFillFieldH) + std::max(0, n - 1) * S(6) + S(10) +
         S(28) + S(10);
}

RECT CopyShelf::FillFieldRect(size_t index) const {
  const int top = fill_rect_.top + S(10) +
                  static_cast<int>(index) * (S(kFillFieldH) + S(6));
  return RECT{fill_rect_.left + S(10) + S(kFillLabelW) + S(6), top,
              fill_rect_.right - S(10), top + S(kFillFieldH)};
}

RECT CopyShelf::FillCopyRect() const {
  const int top = fill_rect_.bottom - S(10) - S(28);
  return RECT{fill_rect_.right - S(10) - S(84), top, fill_rect_.right - S(10),
              top + S(28)};
}

RECT CopyShelf::FillCancelRect() const {
  const RECT copy = FillCopyRect();
  return RECT{copy.left - S(8) - S(72), copy.top, copy.left - S(8),
              copy.bottom};
}

void CopyShelf::OpenFill(uint64_t id) {
  const ShelfCard* card = model_.Find(id);
  if (card == nullptr || !NeedsFill(*card) || panel_ == nullptr || anim_) {
    return;
  }
  if (edit_ != nullptr) EndEdit(true, /*relayout=*/false);
  if (fill_id_ != 0) CloseFill(false);
  card = model_.Find(id);
  if (card == nullptr) return;
  std::vector<std::wstring> names = TemplateBlankNames(card->text);
  if (names.size() > kMaxFillFields) names.resize(kMaxFillFields);
  const HINSTANCE inst = ::GetModuleHandleW(nullptr);
  for (size_t i = 0; i < names.size(); ++i) {
    HWND e = ::CreateWindowExW(0, L"EDIT", L"",
                               WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 0, 0, 0,
                               0, panel_, nullptr, inst, nullptr);
    if (e == nullptr) break;
    ::SendMessageW(e, WM_SETFONT, reinterpret_cast<WPARAM>(font_), FALSE);
    ::SendMessageW(e, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN,
                   MAKELPARAM(0, 0));
    ::SendMessageW(e, EM_SETLIMITTEXT, 2000, 0);
    SubclassEdit(e);
    fill_edits_.push_back(e);
  }
  if (fill_edits_.empty()) return;
  names.resize(fill_edits_.size());
  fill_id_ = id;
  fill_names_ = std::move(names);
  down_id_ = 0;
  down_part_ = Part::kNone;
  if (::GetCapture() == panel_) ::ReleaseCapture();
  hover_id_ = 0;
  hover_part_ = Part::kNone;
  HideTip();
  UpdateTip();
  TakeKeyboard();
  Layout();  // places the box and its fields (PositionFill)
  if (fill_id_ != 0 && !fill_edits_.empty()) ::SetFocus(fill_edits_[0]);
  UpdateEscHotKey();
  UpdateTickTimer();
}

void CopyShelf::CloseFill(bool give_back) {
  if (fill_id_ == 0) return;
  fill_id_ = 0;
  std::vector<HWND> edits;
  edits.swap(fill_edits_);
  fill_names_.clear();
  fill_rect_ = RECT{0, 0, 0, 0};
  for (HWND e : edits) ::DestroyWindow(e);
  if (!search_focused_) ReleaseKeyboard(give_back);
  if (panel_ != nullptr) {
    ::InvalidateRect(panel_, nullptr, FALSE);
    ::PostMessageW(panel_, kRelayoutMessage, 0, 0);
  }
  UpdateTickTimer();
}

void CopyShelf::CopyFill() {
  const uint64_t id = fill_id_;
  const ShelfCard* card = model_.Find(id);
  if (card == nullptr) {
    CloseFill(true);
    return;
  }
  std::map<std::wstring, std::wstring> values;
  for (size_t i = 0; i < fill_edits_.size() && i < fill_names_.size(); ++i) {
    std::wstring value;
    const int n = ::GetWindowTextLengthW(fill_edits_[i]);
    if (n > 0) {
      value.resize(static_cast<size_t>(n) + 1);
      const int got = ::GetWindowTextW(fill_edits_[i], value.data(), n + 1);
      value.resize(static_cast<size_t>(std::max(0, got)));
    }
    values[fill_names_[i]] = value;
  }
  const std::wstring result = FillTemplate(card->text, values);
  // The shelf's own write: no new card.
  const bool ok = !result.empty() && PutOnClipboard(TextItems(result));
  CloseFill(true);
  Flash(id, ok ? L"コピーしました" : L"コピーできませんでした", ok);
}

// The box under its card (above it when there is no room below), inside the
// card area; the card stays in view.
void CopyShelf::PositionFill() {
  if (fill_id_ == 0) return;
  const ShelfCard* card = model_.Find(fill_id_);
  const int slot = SlotOfId(fill_id_);
  if (card == nullptr || slot < 0 || !NeedsFill(*card) || anim_ ||
      !::IsWindowVisible(panel_)) {
    CloseFill(false);
    return;
  }
  const RECT body = BodyRect();
  RECT row = SlotRect(slot);
  if (row.top < body.top) {
    scroll_ = std::clamp(scroll_ - static_cast<int>(body.top - row.top), 0,
                         MaxScroll());
  } else if (row.bottom > body.bottom) {
    scroll_ = std::clamp(scroll_ + static_cast<int>(row.bottom - body.bottom),
                         0, MaxScroll());
  }
  row = SlotRect(slot);
  const int h = FillHeight();
  int top = row.bottom + S(3);
  if (top + h > body.bottom) {
    top = row.top - S(3) - h;
    if (top < body.top) top = std::max<int>(body.top, body.bottom - h);
  }
  fill_rect_ = RECT{row.left, top, row.right, top + h};
  for (size_t i = 0; i < fill_edits_.size(); ++i) {
    const RECT f = FillFieldRect(i);
    const int eh = std::min<int>(S(18), f.bottom - f.top);
    const int et = f.top + (f.bottom - f.top - eh) / 2;
    ::SetWindowPos(fill_edits_[i], HWND_TOP, f.left + S(6), et,
                   std::max<int>(1, f.right - f.left - S(12)), eh,
                   SWP_NOACTIVATE | SWP_SHOWWINDOW);
  }
}

void CopyShelf::DrawFill(HDC dc) {
  if (fill_id_ == 0) return;
  DrawRound(dc, fill_rect_, S(kRadius), look_.card, look_.line);
  const HWND focus = ::GetFocus();
  for (size_t i = 0; i < fill_edits_.size() && i < fill_names_.size(); ++i) {
    const RECT f = FillFieldRect(i);
    RECT label = {fill_rect_.left + S(10), f.top, f.left - S(6), f.bottom};
    ::SelectObject(dc, font_small_);
    ::SetTextColor(dc, look_.ink);
    ::DrawTextW(dc, fill_names_[i].c_str(),
                static_cast<int>(fill_names_[i].size()), &label,
                DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS |
                    DT_NOPREFIX);
    DrawRound(dc, f, S(5), look_.card,
              focus == fill_edits_[i] ? look_.accent : look_.line);
  }
  const RECT copy = FillCopyRect();
  const bool hot_copy = hover_part_ == Part::kFillCopy;
  const COLORREF fill = hot_copy ? Blend(look_.accent_fill, RGB(0, 0, 0), 0.15)
                                  : look_.accent_fill;
  DrawRound(dc, copy, S(6), fill, fill);
  RECT t = copy;
  ::SelectObject(dc, font_bold_);
  ::SetTextColor(dc, kWhite);
  ::DrawTextW(dc, L"コピー", -1, &t,
              DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_NOPREFIX);
  const RECT cancel = FillCancelRect();
  const bool hot_cancel = hover_part_ == Part::kFillCancel;
  if (hot_cancel) DrawRound(dc, cancel, S(6), look_.hover, look_.hover);
  RECT c = cancel;
  ::SelectObject(dc, font_small_);
  ::SetTextColor(dc, hot_cancel ? look_.accent : look_.ink);
  ::DrawTextW(dc, L"やめる", -1, &c,
              DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_NOPREFIX);
}

// --- Window procedures -----------------------------------------------------------------

LRESULT CopyShelf::OnHost(UINT msg, WPARAM wp, LPARAM lp) {
  switch (msg) {
    case WM_CLIPBOARDUPDATE:
      OnClipboardUpdate();
      return 0;
    case WM_TIMER:
      switch (wp) {
        case kTimerRetry:
          OnClipboardUpdate();
          break;
        case kTimerTick:
          OnTick();
          break;
        case kTimerFade:
          OnFade();
          break;
        case kTimerFlash:
          ::KillTimer(host_, kTimerFlash);
          flash_id_ = 0;
          flash_text_.clear();
          ::InvalidateRect(panel_, nullptr, FALSE);
          break;
        case kTimerWatch:
          OnWatch();
          break;
        case kTimerDownloads:
          CheckDownloads();
          break;
        case kTimerDragFiles:
          if (!DeleteDragFiles(DragFolderPath(), kDragFileSeconds)) {
            ::KillTimer(host_, kTimerDragFiles);
          }
          break;
        case kTimerAnim:
          OnAnim();
          break;
        case kTimerNotice:
          ::KillTimer(host_, kTimerNotice);
          capture_reading_ = false;  // no answer came: given up
          notice_text_.clear();
          Layout();
          break;
        default:
          break;
      }
      return 0;
    case kOcrMessage:
      OnOcrDone(reinterpret_cast<OcrDone*>(lp));
      return 0;
    case kCaptureCancelMessage:
      if (!capture_) return 0;
      if (wp == 1) {
        FinishScreenCapture(OverlaySelection());
      } else {
        CancelScreenCapture();
      }
      return 0;
    case WM_HOTKEY:
      if (wp == kHotKeyEsc) ClearSelection();
      return 0;
    case kTrayMessage:
      switch (LOWORD(lp)) {
        case WM_LBUTTONUP:
          if (open_ && !place_.open_pinned) {
            ClosePanel();
          } else {
            OpenPanel(OpenReason::kShow);
          }
          break;
        case WM_RBUTTONUP:
        case WM_CONTEXTMENU:
          ShowMenu(true);
          break;
        default:
          break;
      }
      return 0;
    case kDownloadMessage: {
      std::unique_ptr<std::wstring> path(reinterpret_cast<std::wstring*>(lp));
      if (path != nullptr) OnDownloadFile(std::move(*path));
      return 0;
    }
    case WM_DISPLAYCHANGE:
    case WM_SETTINGCHANGE:
      ReadLook();
      if (search_edit_ != nullptr) {
        ::InvalidateRect(search_edit_, nullptr, TRUE);
      }
      Layout();
      return 0;
    case WM_QUERYENDSESSION:
      return TRUE;
    case WM_CLOSE:
      ::PostQuitMessage(0);
      return 0;
    default:
      break;
  }
  if (msg != 0 && msg == show_msg_) {
    OpenPanel(OpenReason::kShow);
    return 0;
  }
  if (msg != 0 && msg == reload_msg_) {
    RefreshSettings();
    Layout();
    return 0;
  }
  if (msg != 0 && msg == taskbar_created_msg_) {
    tray_added_ = false;
    AddTrayIcon();
    Layout();
    return 0;
  }
  return ::DefWindowProcW(host_, msg, wp, lp);
}

LRESULT CopyShelf::OnHandle(UINT msg, WPARAM wp, LPARAM lp) {
  switch (msg) {
    case WM_MOUSEACTIVATE:
      return MA_NOACTIVATE;
    case WM_ERASEBKGND:
      return 1;
    case WM_PAINT: {
      PAINTSTRUCT ps;
      HDC dc = ::BeginPaint(handle_, &ps);
      PaintHandle(dc);
      ::EndPaint(handle_, &ps);
      return 0;
    }
    case WM_MOUSEMOVE: {
      if (!handle_tracking_) {
        TRACKMOUSEEVENT tme = {sizeof(tme), TME_LEAVE, handle_, 0};
        handle_tracking_ = ::TrackMouseEvent(&tme) != FALSE;
      }
      POINT pt;
      ::GetCursorPos(&pt);
      if (handle_down_) {
        const int dx = std::abs(pt.x - handle_down_pt_.x);
        const int dy = std::abs(pt.y - handle_down_pt_.y);
        if (moving_ || dx > ::GetSystemMetrics(SM_CXDRAG) ||
            dy > ::GetSystemMetrics(SM_CYDRAG)) {
          MoveHandleTo(pt);
        }
        return 0;
      }
      if (!handle_hover_) {
        handle_hover_ = true;
        ::InvalidateRect(handle_, nullptr, FALSE);
        if (!click_only_) OpenPanel(OpenReason::kHover);
        UpdateTickTimer();
        StartFade();
      }
      return 0;
    }
    case WM_MOUSELEAVE:
      handle_tracking_ = false;
      return 0;
    case WM_LBUTTONDOWN:
      handle_down_ = true;
      ::GetCursorPos(&handle_down_pt_);
      ::SetCapture(handle_);
      return 0;
    case WM_LBUTTONUP: {
      const bool was_down = handle_down_;
      handle_down_ = false;
      if (::GetCapture() == handle_) ::ReleaseCapture();
      if (moving_) {
        FinishMove();
      } else if (was_down) {
        if (place_.open_pinned) {
          // A click puts a pinned shelf away.
          place_.open_pinned = false;
          SavePlace();
          ClosePanel();
        } else if (open_ && open_reason_ != OpenReason::kHover) {
          ClosePanel();
        } else {
          OpenPanel(OpenReason::kClick);
          open_reason_ = OpenReason::kClick;
        }
      }
      return 0;
    }
    case WM_CAPTURECHANGED:
      if (handle_down_ || moving_) {
        handle_down_ = false;
        FinishMove();
      }
      return 0;
    case WM_RBUTTONUP:
      ShowMenu(false);
      return 0;
    case WM_DPICHANGED:
      Layout();
      return 0;
    default:
      break;
  }
  return ::DefWindowProcW(handle_, msg, wp, lp);
}

LRESULT CopyShelf::OnOverlay(UINT msg, WPARAM wp, LPARAM lp) {
  const HWND hwnd = overlay_;
  switch (msg) {
    case WM_ERASEBKGND:
      return 1;
    case WM_PAINT: {
      PAINTSTRUCT ps;
      HDC dc = ::BeginPaint(hwnd, &ps);
      PaintOverlay(dc, ps.rcPaint);
      ::EndPaint(hwnd, &ps);
      return 0;
    }
    case WM_LBUTTONDOWN: {
      const POINT pt = {static_cast<short>(LOWORD(lp)),
                        static_cast<short>(HIWORD(lp))};
      selecting_ = true;
      sel_from_ = sel_to_ = pt;
      ::SetCapture(hwnd);
      ::InvalidateRect(hwnd, &capture_label_, FALSE);
      return 0;
    }
    case WM_MOUSEMOVE: {
      if (!selecting_) return 0;
      RECT before = OverlaySelection();
      sel_to_ = POINT{static_cast<short>(LOWORD(lp)),
                      static_cast<short>(HIWORD(lp))};
      RECT after = OverlaySelection();
      RECT both = {};
      ::UnionRect(&both, &before, &after);
      ::InflateRect(&both, S(4), S(4));
      ::InvalidateRect(hwnd, &both, FALSE);
      return 0;
    }
    case WM_LBUTTONUP: {
      if (!selecting_) return 0;
      sel_to_ = POINT{static_cast<short>(LOWORD(lp)),
                      static_cast<short>(HIWORD(lp))};
      if (::GetCapture() == hwnd) ::ReleaseCapture();
      const RECT r = OverlaySelection();
      if (r.right - r.left < S(4) || r.bottom - r.top < S(4)) {
        // Only a click: choose again.
        selecting_ = false;
        ::InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
      }
      ::PostMessageW(host_, kCaptureCancelMessage, 1, 0);
      return 0;
    }
    case WM_CAPTURECHANGED:
      if (reinterpret_cast<HWND>(lp) != hwnd && selecting_) {
        selecting_ = false;
        ::InvalidateRect(hwnd, nullptr, FALSE);
      }
      return 0;
    case WM_RBUTTONDOWN:
      return 0;
    case WM_RBUTTONUP:
      ::PostMessageW(host_, kCaptureCancelMessage, 0, 0);
      return 0;
    case WM_KEYDOWN:
      if (wp == VK_ESCAPE) {
        ::PostMessageW(host_, kCaptureCancelMessage, 0, 0);
        return 0;
      }
      break;
    case WM_ACTIVATE:
      // Another window came up (Alt+Tab, Win key): stop.
      if (LOWORD(wp) == WA_INACTIVE) {
        ::PostMessageW(host_, kCaptureCancelMessage, 0, 0);
      }
      break;
    case WM_CLOSE:
      ::PostMessageW(host_, kCaptureCancelMessage, 0, 0);
      return 0;
    default:
      break;
  }
  return ::DefWindowProcW(hwnd, msg, wp, lp);
}

namespace {
const wchar_t* ZoneCursor(int zone) {
  const bool h = (zone & (kZoneLeft | kZoneRight)) != 0;
  const bool v = (zone & (kZoneTop | kZoneBottom)) != 0;
  if (h && v) {
    const bool main_diagonal = ((zone & kZoneLeft) && (zone & kZoneTop)) ||
                               ((zone & kZoneRight) && (zone & kZoneBottom));
    return main_diagonal ? IDC_SIZENWSE : IDC_SIZENESW;
  }
  return h ? IDC_SIZEWE : IDC_SIZENS;
}
}  // namespace

LRESULT CopyShelf::OnPanel(UINT msg, WPARAM wp, LPARAM lp) {
  switch (msg) {
    case WM_MOUSEACTIVATE:
      // Only while a card is being edited, or a box on the shelf has the
      // keyboard, may the shelf be activated (it needs the keyboard then).
      return (edit_ != nullptr || fill_id_ != 0 ||
              (search_focused_ && ::GetForegroundWindow() == panel_))
                 ? MA_ACTIVATE
                 : MA_NOACTIVATE;
    case kTakeKeyboardMessage:
      if (search_focused_ && ::GetFocus() == search_edit_ &&
          ::GetForegroundWindow() != panel_) {
        TakeKeyboard();
        if (::GetFocus() != search_edit_) ::SetFocus(search_edit_);
      }
      return 0;
    case kRelayoutMessage:
      Layout();
      return 0;
    case kFillDoneMessage:
      if (fill_id_ != 0) {
        if (wp == 1) {
          CopyFill();
        } else {
          CloseFill(true);
        }
      }
      return 0;
    case WM_COMMAND:
      if (search_edit_ != nullptr &&
          reinterpret_cast<HWND>(lp) == search_edit_ &&
          HIWORD(wp) == EN_CHANGE) {
        OnSearchChanged();
        return 0;
      }
      if (HIWORD(wp) == EN_CHANGE && fill_id_ != 0) {
        return 0;
      }
      if (HIWORD(wp) == EN_CHANGE && edit_ != nullptr &&
          reinterpret_cast<HWND>(lp) == edit_) {
        PositionEdit();  // one line or two
        return 0;
      }
      break;
    case WM_ERASEBKGND:
      return 1;
    case WM_PAINT: {
      PAINTSTRUCT ps;
      HDC dc = ::BeginPaint(panel_, &ps);
      PaintPanel(dc);
      ::EndPaint(panel_, &ps);
      return 0;
    }
    case WM_CTLCOLOREDIT:
      if ((edit_ != nullptr && reinterpret_cast<HWND>(lp) == edit_) ||
          (search_edit_ != nullptr &&
           reinterpret_cast<HWND>(lp) == search_edit_) ||
          (fill_id_ != 0 &&
           std::find(fill_edits_.begin(), fill_edits_.end(),
                     reinterpret_cast<HWND>(lp)) != fill_edits_.end())) {
        HDC dc = reinterpret_cast<HDC>(wp);
        ::SetTextColor(dc, look_.ink);
        ::SetBkColor(dc, look_.card);
        return reinterpret_cast<LRESULT>(edit_brush_);
      }
      break;
    case WM_SETCURSOR: {
      if (reinterpret_cast<HWND>(wp) != panel_ || LOWORD(lp) != HTCLIENT) {
        break;  // the edit box sets its own (I-beam) cursor
      }
      const wchar_t* cursor = IDC_ARROW;
      POINT pt;
      if (!anim_ && ::GetCursorPos(&pt)) {
        ::ScreenToClient(panel_, &pt);
        const Hit hit = HitTest(pt);
        switch (hit.part) {
          case Part::kResize:
            cursor = ZoneCursor(hit.zone);
            break;
          case Part::kHeader:
          case Part::kBackground:
            cursor = IDC_SIZEALL;  // drag to move the shelf
            break;
          case Part::kGrip:
          case Part::kBody:
            cursor = IDC_HAND;  // drag out, or click to copy
            break;
          case Part::kPin:
          case Part::kCheck:
          case Part::kHeaderCapture:
          case Part::kSearchClear:
          case Part::kBarPaste:
          case Part::kBarClear:
          case Part::kFillCopy:
          case Part::kFillCancel:
          case Part::kNotice:
            cursor = IDC_HAND;  // a button
            break;
          case Part::kText:
          case Part::kSearch:
            cursor = IDC_IBEAM;  // click to edit / to type
            break;
          default:
            break;
        }
      }
      ::SetCursor(::LoadCursorW(nullptr, cursor));
      return TRUE;
    }
    case WM_MOUSEMOVE: {
      if (anim_) return 0;
      if (!panel_tracking_) {
        TRACKMOUSEEVENT tme = {sizeof(tme), TME_LEAVE, panel_, 0};
        panel_tracking_ = ::TrackMouseEvent(&tme) != FALSE;
      }
      if (panel_drag_ != PanelDrag::kNone) {
        UpdatePanelDrag();
        return 0;
      }
      const POINT pt = {static_cast<short>(LOWORD(lp)),
                        static_cast<short>(HIWORD(lp))};
      const Hit hit = HitTest(pt);
      const ShelfCard* card = CardAtSlot(hit.slot);
      const uint64_t id = card == nullptr ? 0 : card->id;
      if (id != hover_id_ || hit.part != hover_part_) {
        hover_id_ = id;
        hover_part_ = hit.part;
        ::InvalidateRect(panel_, nullptr, FALSE);
      }
      UpdateTip();
      RelayToTip(msg, wp, lp);
      StartFade();
      // A press that moves starts the drag out, from anywhere on the card
      // (never an edit).
      if (down_id_ != 0 && !in_drag_ &&
          (down_part_ == Part::kGrip || down_part_ == Part::kText ||
           down_part_ == Part::kBody)) {
        const int dx = std::abs(pt.x - down_pt_.x);
        const int dy = std::abs(pt.y - down_pt_.y);
        if (dx > ::GetSystemMetrics(SM_CXDRAG) ||
            dy > ::GetSystemMetrics(SM_CYDRAG)) {
          StartDrag(down_id_);
        }
      }
      return 0;
    }
    case WM_MOUSELEAVE:
      panel_tracking_ = false;
      if (hover_id_ != 0 || hover_part_ != Part::kNone) {
        hover_id_ = 0;
        hover_part_ = Part::kNone;
        ::InvalidateRect(panel_, nullptr, FALSE);
      }
      HideTip();
      UpdateTip();
      StartFade();
      return 0;
    case WM_MOUSEWHEEL: {
      if (anim_ || MaxScroll() == 0) return 0;
      if (edit_ != nullptr) EndEdit(true);
      HideTip();
      const int delta = GET_WHEEL_DELTA_WPARAM(wp);
      SetScroll(scroll_ - delta * (S(kCardH) + S(kGap)) / WHEEL_DELTA);
      return 0;
    }
    case WM_LBUTTONDOWN: {
      if (anim_) return 0;
      HideTip();
      RelayToTip(msg, wp, lp);
      // A click anywhere on the shelf outside the edit box saves the edit.
      if (edit_ != nullptr) EndEdit(true);
      const POINT pt = {static_cast<short>(LOWORD(lp)),
                        static_cast<short>(HIWORD(lp))};
      const Hit hit = HitTest(pt);
      // A click outside the fill-in box puts it away.
      if (fill_id_ != 0 && hit.part != Part::kFill &&
          hit.part != Part::kFillCopy && hit.part != Part::kFillCancel) {
        CloseFill(false);
      }
      if (hit.part == Part::kSearch) {
        if (search_edit_ != nullptr) {
          ::SetFocus(search_edit_);
          ::SendMessageW(search_edit_, EM_SETSEL, 0, -1);
        }
        return 0;
      }
      if (hit.part == Part::kFill) return 0;
      // Ctrl / Shift + click on a text card: choose it (まとめて貼る).
      if (multi_paste_on_ && hit.slot >= 0 &&
          (hit.part == Part::kGrip || hit.part == Part::kText ||
           hit.part == Part::kBody || hit.part == Part::kCheck) &&
          (wp & (MK_CONTROL | MK_SHIFT)) != 0) {
        const ShelfCard* card = CardAtSlot(hit.slot);
        if (card != nullptr && Selectable(*card)) {
          if ((wp & MK_SHIFT) != 0) {
            SelectRange(card->id);
          } else {
            ToggleSelect(card->id);
          }
          return 0;
        }
      }
      if (hit.part == Part::kResize) {
        BeginPanelDrag(PanelDrag::kResize, hit.zone);
        return 0;
      }
      if (hit.part == Part::kHeader || hit.part == Part::kBackground) {
        BeginPanelDrag(PanelDrag::kMove, 0);
        return 0;
      }
      const ShelfCard* card = CardAtSlot(hit.slot);
      down_part_ = hit.part;
      down_id_ = card == nullptr ? 0 : card->id;
      down_pt_ = pt;
      if (hit.part != Part::kNone) ::SetCapture(panel_);
      return 0;
    }
    case WM_LBUTTONUP: {
      if (panel_drag_ != PanelDrag::kNone) {
        EndPanelDrag();
        return 0;
      }
      // Read the press before letting the mouse go (WM_CAPTURECHANGED
      // clears it).
      const Part part = down_part_;
      const uint64_t down_id = down_id_;
      down_id_ = 0;
      down_part_ = Part::kNone;
      if (::GetCapture() == panel_) ::ReleaseCapture();
      const POINT pt = {static_cast<short>(LOWORD(lp)),
                        static_cast<short>(HIWORD(lp))};
      const Hit hit = HitTest(pt);
      const ShelfCard* card = CardAtSlot(hit.slot);
      const uint64_t id = card == nullptr ? 0 : card->id;
      if (anim_ || hit.part != part) return 0;
      if (part == Part::kHeaderClose) {
        CloseFromButton();
        return 0;
      }
      switch (part) {
        case Part::kHeaderCapture:
          StartScreenCapture();
          return 0;
        case Part::kSearchClear:
          ClearSearch();
          if (search_edit_ != nullptr && search_focused_) {
            ::SetFocus(search_edit_);
          }
          return 0;
        case Part::kNotice:
          if (!capture_reading_) ShowNotice(L"", 0);
          return 0;
        case Part::kBarPaste:
          PasteSelected();
          return 0;
        case Part::kBarClear:
          ClearSelection();
          return 0;
        case Part::kFillCopy:
          CopyFill();
          return 0;
        case Part::kFillCancel:
          CloseFill(true);
          return 0;
        default:
          break;
      }
      if (id == 0 || id != down_id) return 0;
      switch (part) {
        case Part::kCheck:
          ToggleSelect(id);
          break;
        case Part::kGrip:
        case Part::kBody:
          ActivateCard(id);  // copy
          break;
        case Part::kText:
          StartEdit(id, &pt);
          break;
        case Part::kPin:
          TogglePin(id);
          break;
        default:
          break;
      }
      UpdateTip();
      return 0;
    }
    case WM_CAPTURECHANGED:
      if (reinterpret_cast<HWND>(lp) != panel_) {
        if (panel_drag_ != PanelDrag::kNone) EndPanelDrag();
        // A press whose WM_LBUTTONUP will never come (another window took
        // the mouse): forget it, or the shelf would count as busy for good.
        // (The drag out of a card ends its own press.)
        if (!in_drag_) {
          down_id_ = 0;
          down_part_ = Part::kNone;
        }
      }
      return 0;
    case WM_ACTIVATE:
      // The person went to another window while a card was being edited:
      // save it (as a click elsewhere does).
      if (LOWORD(wp) == WA_INACTIVE && edit_ != nullptr) {
        ::PostMessageW(panel_, kEditDoneMessage, 1, edit_serial_);
      }
      if (LOWORD(wp) == WA_INACTIVE && fill_id_ != 0) {
        ::PostMessageW(panel_, kFillDoneMessage, 0, 0);
      }
      if (LOWORD(wp) != WA_INACTIVE && edit_ == nullptr) {
        // The keyboard stays in the box that has it (not the shelf).
        HWND target = nullptr;
        if (fill_id_ != 0 && !fill_edits_.empty()) {
          const HWND focus = ::GetFocus();
          target = std::find(fill_edits_.begin(), fill_edits_.end(), focus) !=
                           fill_edits_.end()
                       ? focus
                       : fill_edits_[0];
        } else if (search_focused_ && search_edit_ != nullptr) {
          target = search_edit_;
        }
        if (target != nullptr) {
          if (::GetFocus() != target) ::SetFocus(target);
          return 0;
        }
      }
      break;
    case WM_RBUTTONUP: {
      if (anim_ || panel_drag_ != PanelDrag::kNone) return 0;
      HideTip();
      if (edit_ != nullptr) EndEdit(true);
      const POINT pt = {static_cast<short>(LOWORD(lp)),
                        static_cast<short>(HIWORD(lp))};
      const Hit hit = HitTest(pt);
      if (hit.part == Part::kFill || hit.part == Part::kFillCopy ||
          hit.part == Part::kFillCancel || hit.part == Part::kSearch ||
          hit.part == Part::kSearchClear) {
        return 0;
      }
      CloseFill(false);
      const ShelfCard* card = CardAtSlot(hit.slot);
      if (card != nullptr) {
        ShowCardMenu(card->id);
      } else {
        ShowMenu(false);
      }
      return 0;
    }
    case kEditDoneMessage:
      if (edit_ != nullptr && lp == edit_serial_) EndEdit(wp != 0);
      return 0;
    case WM_DPICHANGED:
      if (panel_drag_ == PanelDrag::kNone) Layout();
      return 0;
    default:
      break;
  }
  return ::DefWindowProcW(panel_, msg, wp, lp);
}

}  // namespace

int RunCopyShelf(bool show) {
  // One shelf per user session.
  HANDLE mutex = ::CreateMutexW(nullptr, FALSE, kMutexName);
  if (mutex == nullptr) return 1;
  if (::GetLastError() == ERROR_ALREADY_EXISTS) {
    if (show) {
      const UINT show_msg = ::RegisterWindowMessageW(kShowMessageName);
      for (int i = 0; i < 20; ++i) {
        const HWND host = FindShelfHost();
        if (host != nullptr) {
          ::PostMessageW(host, show_msg, 0, 0);
          break;
        }
        ::Sleep(100);
      }
    }
    ::CloseHandle(mutex);
    return 0;
  }

  config::ConfigHandler::Reload();
  if (!config::ConfigHandler::GetSharedConfig()->run_with_you_copy_shelf() &&
      !show) {
    ::CloseHandle(mutex);
    return 0;
  }

  UsePerMonitorDpiOnThisThread();
  const HRESULT ole = ::OleInitialize(nullptr);
  auto shelf = std::make_unique<CopyShelf>();
  g_shelf = shelf.get();
  int result = 0;
  // The installer and the updater set this event to ask the shelf to quit
  // before files are replaced (base/sakiyomi_process_names.h). Manual reset;
  // cleared here in case an old handle kept it signalled.
  HANDLE quit_event = ::CreateEventW(
      nullptr, TRUE, FALSE, sakiyomi_process_names::kCopyShelfQuitEventName);
  if (quit_event != nullptr) ::ResetEvent(quit_event);
  if (shelf->Create(show)) {
    bool running = true;
    while (running) {
      const DWORD count = quit_event != nullptr ? 1 : 0;
      const DWORD wait = ::MsgWaitForMultipleObjectsEx(
          count, quit_event != nullptr ? &quit_event : nullptr, INFINITE,
          QS_ALLINPUT, MWMO_INPUTAVAILABLE);
      if (count == 1 && wait == WAIT_OBJECT_0) {
        // Quit the same way as WM_CLOSE (shelf->Destroy() below removes the
        // tray icon and saves the place).
        ::ResetEvent(quit_event);
        ::PostQuitMessage(0);
      }
      MSG msg;
      while (::PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
        if (msg.message == WM_QUIT) {
          running = false;
          break;
        }
        ::TranslateMessage(&msg);
        ::DispatchMessageW(&msg);
      }
    }
  } else {
    result = 1;
  }
  if (quit_event != nullptr) ::CloseHandle(quit_event);
  shelf->Destroy();
  g_shelf = nullptr;
  shelf.reset();
  if (SUCCEEDED(ole)) ::OleUninitialize();
  ::CloseHandle(mutex);
  return result;
}

}  // namespace copy_shelf
}  // namespace win32
}  // namespace mozc
