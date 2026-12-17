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
#include "win32/copy_shelf/copy_shelf_ipc.h"
#include "win32/copy_shelf/copy_shelf_model.h"

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "comctl32.lib")  // the tooltip of the pins

namespace mozc {
namespace win32 {
namespace copy_shelf {
namespace {

constexpr wchar_t kHandleClass[] = L"SakiyomiCopyShelfHandle";
constexpr wchar_t kPanelClass[] = L"SakiyomiCopyShelfPanel";
constexpr wchar_t kShelfTitle[] = L"sakiyomi コピー棚";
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
constexpr UINT kTrayId = 1;

constexpr UINT_PTR kTimerRetry = 1;      // clipboard busy: read again
constexpr UINT_PTR kTimerTick = 2;       // 250 ms while open / glowing
constexpr UINT_PTR kTimerFade = 3;       // 25 ms opacity steps
constexpr UINT_PTR kTimerFlash = 4;      // end of a card message
constexpr UINT_PTR kTimerWatch = 5;      // 2 s: full screen, top-most
constexpr UINT_PTR kTimerDownloads = 6;  // 1 s while downloads are pending
constexpr UINT_PTR kTimerAnim = 7;       // 15 ms steps while opening / closing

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
// The right-click menu of a card.
constexpr UINT kCmdCardCopy = 20;
constexpr UINT kCmdCardEdit = 21;
constexpr UINT kCmdCardPin = 22;
constexpr UINT kCmdCardRemove = 24;

// Sizes at 96 DPI.
constexpr int kCardW = 372;
constexpr int kCardH = 52;
constexpr int kHeaderH = 36;
constexpr int kGap = 4;
constexpr int kShadow = 1;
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

constexpr COLORREF kBlue = RGB(0x2F, 0x5B, 0xEA);
constexpr COLORREF kTeal = RGB(0x15, 0x9A, 0x7A);
constexpr COLORREF kText = RGB(0x4B, 0x52, 0x63);  // muted
constexpr COLORREF kSubText = RGB(0x8A, 0x91, 0xA1);
constexpr COLORREF kWarnText = RGB(0xB5, 0x5A, 0x4E);
constexpr COLORREF kQuiet = RGB(0xB4, 0xBA, 0xC7);  // idle buttons
constexpr COLORREF kBorder = RGB(0xE3, 0xE7, 0xF0);
constexpr COLORREF kShadowColor = RGB(0xEE, 0xF0, 0xF6);
constexpr COLORREF kWhite = RGB(0xFF, 0xFF, 0xFF);
constexpr COLORREF kHoverBg = RGB(0xF2, 0xF5, 0xFF);
constexpr COLORREF kHandleEmpty = RGB(0xC3, 0xC8, 0xD3);
constexpr COLORREF kHandleRest = RGB(0x7F, 0x97, 0xE6);
constexpr COLORREF kGlow = RGB(0x4E, 0x82, 0xFF);
constexpr COLORREF kCloseHot = RGB(0xE8, 0x11, 0x23);  // as a window's ×
constexpr COLORREF kScrollBar = RGB(0xCF, 0xD4, 0xDE);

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

void DrawRound(HDC dc, const RECT& r, int radius, COLORREF fill,
               COLORREF border) {
  HBRUSH brush = ::CreateSolidBrush(fill);
  HPEN pen = ::CreatePen(PS_SOLID, 1, border);
  HGDIOBJ old_brush = ::SelectObject(dc, brush);
  HGDIOBJ old_pen = ::SelectObject(dc, pen);
  ::RoundRect(dc, r.left, r.top, r.right + 1, r.bottom + 1, radius * 2,
              radius * 2);
  ::SelectObject(dc, old_brush);
  ::SelectObject(dc, old_pen);
  ::DeleteObject(brush);
  ::DeleteObject(pen);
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
  HBRUSH brush = ::CreateSolidBrush(color);
  HPEN pen = ::CreatePen(PS_SOLID, 1, color);
  HGDIOBJ ob = ::SelectObject(dc, brush);
  HGDIOBJ op = ::SelectObject(dc, pen);
  ::Ellipse(dc, left, top, left + size, top + size);
  ::SelectObject(dc, ob);
  ::SelectObject(dc, op);
  ::DeleteObject(brush);
  ::DeleteObject(pen);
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

LocalDateTime ToLocalDateTime(int64_t unix_seconds) {
  LocalDateTime out;
  const __time64_t t = static_cast<__time64_t>(unix_seconds);
  struct tm lt = {};
  if (_localtime64_s(&lt, &t) != 0) return out;
  out.year = lt.tm_year + 1900;
  out.month = lt.tm_mon + 1;
  out.day = lt.tm_mday;
  out.hour = lt.tm_hour;
  out.minute = lt.tm_min;
  return out;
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
  LRESULT OnHost(UINT msg, WPARAM wp, LPARAM lp);
  LRESULT OnHandle(UINT msg, WPARAM wp, LPARAM lp);
  LRESULT OnPanel(UINT msg, WPARAM wp, LPARAM lp);
  LRESULT OnEdit(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

  // Settings.
  void RefreshSettings();
  void ApplyEnabled(bool enabled);
  void SaveEnabled(bool enabled);
  void SaveStayClosed(bool stay_closed);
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
  std::wstring TimeLabel(const ShelfCard& card) const;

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
  RECT EditRect(int slot) const;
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
    return hidden_for_fullscreen_ || hidden_by_user_;
  }
  void HideHandleForNow();
  // "コピーしたときに棚を開かない" (run_with_you_copy_shelf_stay_closed).
  bool stay_closed_ = false;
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
  WNDPROC edit_proc_ = nullptr;
  HWND edit_prev_foreground_ = nullptr;
  HBRUSH edit_brush_ = nullptr;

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
}

bool CopyShelf::Create(bool show) {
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
  edit_brush_ = ::CreateSolidBrush(kWhite);
  CreateTip();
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
  for (HWND* w : {&tip_, &panel_, &handle_, &host_}) {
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
  if (g_shelf != nullptr && g_shelf->edit_proc_ != nullptr) {
    return g_shelf->OnEdit(hwnd, msg, wp, lp);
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
      v->sub = std::to_wstring(n) + L"個・" + FormatSize(total);
    }
    if (card.from_download && !v->missing) v->sub = L"ダウンロード・" + v->sub;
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
  model_.Remove(id);
  AfterModelChange();
}

std::wstring CopyShelf::TimeLabel(const ShelfCard& card) const {
  if (card.copied_at <= 0) return std::wstring();
  return FormatCopiedAt(ToLocalDateTime(card.copied_at),
                        ToLocalDateTime(NowSeconds()));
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
  edit_proc_ = reinterpret_cast<WNDPROC>(::SetWindowLongPtrW(
      edit_, GWLP_WNDPROC,
      reinterpret_cast<LONG_PTR>(&CopyShelf::EditProc)));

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
  edit_prev_foreground_ = ::GetForegroundWindow();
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
  edit_proc_ = nullptr;
  if (panel_ != nullptr) {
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
  const WNDPROC old_proc = edit_proc_;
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
  std::vector<ClipItem> items;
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
    case CardKind::kImage:
      items = ImageItems(card->image);
      break;
  }
  IDataObject* data = new ShelfDataObject(std::move(items));
  IDropSource* source = new ShelfDropSource();
  DWORD effect = DROPEFFECT_NONE;
  in_drag_ = true;
  StartFade();
  ::ReleaseCapture();
  // Copy only: a drop never moves (or deletes) the original file.
  ::DoDragDrop(data, source, DROPEFFECT_COPY, &effect);
  in_drag_ = false;
  data->Release();
  source->Release();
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
  }
  const ShelfPlace place = EffectivePlace(work);
  edge_ = place.edge;
  const ShelfRect handle = HandleRect(place, work, S(kHandleLen),
                                      S(kHandleThick));

  // All cards, in drawing order: the newest on top, older ones below,
  // wherever the handle is (pinned cards are not put apart).
  visible_ = model_.IdsNewestFirst();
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
    const int slots = std::max<int>(1, static_cast<int>(visible_.size()));
    width = S(kCardW) + 2 * pad;
    height = pad + S(kHeaderH) + slots * slot_h - S(kGap) + pad;
    height = std::min(height, std::max(S(kMinPanelH), space));
  }
  const int max_w = std::max(1, area.width());
  const int max_h = std::max(1, area.height());
  width = std::clamp(width, std::min(S(kMinPanelW), max_w), max_w);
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
  const UINT flags = SWP_NOACTIVATE | SWP_NOOWNERZORDER;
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
  StartFade();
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
                    edit_ != nullptr ||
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
  const bool edit_left = edit_ != nullptr && !over &&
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
  if (edit_left) EndEdit(true);
}

void CopyShelf::OnWatch() {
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
  // activating anything.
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
  const int top = pad + S(kHeaderH);
  return RECT{pad, top, PanelWidth() - pad,
              std::max(top, PanelHeight() - pad)};
}

RECT CopyShelf::SlotRect(int slot) const {
  const RECT body = BodyRect();
  const int top = body.top + slot * (S(kCardH) + S(kGap)) - scroll_;
  return RECT{body.left, top, body.right, top + S(kCardH)};
}

RECT CopyShelf::GripRect(int slot) const {
  const RECT r = SlotRect(slot);
  return RECT{r.left, r.top, r.left + S(kGripW), r.bottom};
}

RECT CopyShelf::PinRect(int slot) const {
  const RECT r = SlotRect(slot);
  const int right = r.right - S(4);
  const int top = r.top + (S(kCardH) - S(kPinH)) / 2;
  return RECT{right - S(kPinW), top, right, top + S(kPinH)};
}

// The edit box covers the text and the meta line of the card.
RECT CopyShelf::EditRect(int slot) const {
  const RECT r = SlotRect(slot);
  return RECT{r.left + S(kGripW) + S(2), r.top + S(8),
              PinRect(slot).left - S(4), r.bottom - S(5)};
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
  const RECT close = HeaderCloseRect();
  if (::PtInRect(&close, pt)) {
    hit.part = Part::kHeaderClose;
    return hit;
  }
  const RECT header = HeaderRect();
  if (::PtInRect(&header, pt)) {
    hit.part = Part::kHeader;
    return hit;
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
    if (::PtInRect(&pin, pt)) {
      hit.part = Part::kPin;
    } else if (::PtInRect(&grip, pt)) {
      hit.part = Part::kGrip;
    } else if (CanEdit(*card)) {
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
  RECT text = {h.left + S(6), h.top, close.left - S(4), h.bottom};
  std::wstring label = L"コピー棚";
  if (!model_.empty()) label += L"  " + std::to_wstring(model_.size());
  if (!enabled_) label += L"（オフ）";
  ::SelectObject(dc, font_bold_);
  ::SetTextColor(dc, kText);
  RECT measure = text;
  ::DrawTextW(dc, label.c_str(), static_cast<int>(label.size()), &measure,
              DT_SINGLELINE | DT_LEFT | DT_NOPREFIX | DT_CALCRECT);
  ::DrawTextW(dc, label.c_str(), static_cast<int>(label.size()), &text,
              DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS |
                  DT_NOPREFIX);
  if (place_.open_pinned) {
    // "棚を画面に留める" is on (right-click menu): said quietly.
    RECT note = {measure.right + S(8), h.top, close.left - S(4), h.bottom};
    if (note.right > note.left) {
      const wchar_t* kNote = L"画面に留めています";
      ::SelectObject(dc, font_small_);
      ::SetTextColor(dc, kTeal);
      ::DrawTextW(dc, kNote, -1, &note,
                  DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS |
                      DT_NOPREFIX);
    }
  }
  // The close button, as on any window: red under the mouse.
  const bool hot = hover_part_ == Part::kHeaderClose;
  if (hot) DrawRound(dc, close, S(6), kCloseHot, kCloseHot);
  DrawCross(dc, close, S(5), std::max(1, S(1) + S(1) / 2),
            hot ? kWhite : kSubText);
}

void CopyShelf::DrawHint(HDC dc) {
  RECT r = SlotRect(0);
  DrawRound(dc, r, S(kRadius), kWhite, kBorder);
  ::InflateRect(&r, -S(10), 0);
  const wchar_t* hint =
      enabled_ ? L"コピーしたものがここに並びます（ファイルや画像も）"
               : L"コピー棚はオフです。右クリックでオンにできます";
  ::SelectObject(dc, font_small_);
  ::SetTextColor(dc, kSubText);
  ::DrawTextW(dc, hint, -1, &r,
              DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_END_ELLIPSIS |
                  DT_NOPREFIX);
}

void CopyShelf::DrawCard(HDC dc, int slot) {
  const ShelfCard* card = CardAtSlot(slot);
  if (card == nullptr) return;
  const int unit = std::max(1, S(1));
  const RECT r = SlotRect(slot);
  const bool hover = hover_id_ == card->id;
  const bool editing = edit_ != nullptr && edit_id_ == card->id;
  RECT shadow = r;
  ::OffsetRect(&shadow, 0, S(kShadow));
  DrawRound(dc, shadow, S(kRadius), kShadowColor, kShadowColor);
  COLORREF border = kBorder;
  if (editing) {
    border = kBlue;
  } else if (card->pinned) {
    border = Blend(kBorder, kBlue, 0.45);
  }
  DrawRound(dc, r, S(kRadius), (hover && !editing) ? kHoverBg : kWhite,
            border);

  // The grip: the sign that the card can be dragged (and a click on it
  // copies).
  const bool hot_grip = hover && hover_part_ == Part::kGrip;
  DrawGrip(dc, GripRect(slot), unit,
           hot_grip ? kBlue : (hover ? kSubText : kQuiet));

  auto it = visuals_.find(card->id);
  const CardVisual* v = it == visuals_.end() ? nullptr : &it->second;
  int left = r.left + S(kGripW) + S(2);
  if (card->kind == CardKind::kFiles && v != nullptr && v->icon != nullptr) {
    const int size = S(kIcon);
    const int top = r.top + (S(kCardH) - size) / 2;
    ::DrawIconEx(dc, left, top, v->icon, size, size, 0, nullptr, DI_NORMAL);
    left += size + S(8);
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
  // The push pin: always there, quiet grey until the mouse is on it, blue
  // (filled) while the card is pinned.
  {
    const COLORREF back = (hover && !editing) ? kHoverBg : kWhite;
    const bool hot_pin = hover && hover_part_ == Part::kPin;
    DrawPushPin(dc, PinRect(slot), Scale(),
                (card->pinned || hot_pin) ? kBlue : kQuiet, card->pinned,
                back);
  }
  if (editing) return;  // the edit box shows the text

  const int right = PinRect(slot).left - S(4);
  const int mid = r.top + S(kCardH) / 2;
  RECT title = {left, r.top + S(6), right, mid + S(2)};
  RECT sub = {left, mid + S(1), right, r.bottom - S(5)};

  std::wstring title_text;
  std::wstring sub_text;
  COLORREF sub_color = kSubText;
  bool missing = false;
  switch (card->kind) {
    case CardKind::kText:
      title_text = MakeShelfPreview(card->text, 1, 120);
      if (title_text.empty()) title_text = L"（空白）";
      sub_text = card->long_text ? L"長い文・" +
                                       std::to_wstring(card->text.size()) +
                                       L"文字"
                                 : std::to_wstring(card->text.size()) + L"文字";
      break;
    case CardKind::kFiles:
    case CardKind::kImage:
      if (v != nullptr) {
        title_text = v->title;
        sub_text = v->sub;
        missing = v->missing;
        if (missing) sub_color = kWarnText;
      }
      break;
  }
  const std::wstring when = TimeLabel(*card);
  if (!when.empty()) {
    sub_text = sub_text.empty() ? when : sub_text + L" ・ " + when;
  }
  const bool flashing = flash_id_ == card->id && !flash_text_.empty();
  if (flashing) {
    sub_text = flash_text_;
    sub_color = flash_ok_ ? kTeal : kWarnText;
  }
  ::SelectObject(dc, font_);
  ::SetTextColor(dc, missing ? kSubText : kText);
  ::DrawTextW(dc, title_text.c_str(), static_cast<int>(title_text.size()),
              &title,
              DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS |
                  DT_NOPREFIX);
  ::SelectObject(dc, font_small_);
  ::SetTextColor(dc, sub_color);
  ::DrawTextW(dc, sub_text.c_str(), static_cast<int>(sub_text.size()), &sub,
              DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS |
                  DT_NOPREFIX);
}

void CopyShelf::DrawPanelContent(HDC dc, int w, int h) {
  RECT all = {0, 0, w, h};
  const COLORREF back = RGB(0xF7, 0xF8, 0xFB);
  HBRUSH brush = ::CreateSolidBrush(back);
  ::FillRect(dc, &all, brush);
  ::DeleteObject(brush);
  DrawRound(dc, RECT{0, 0, w - 1, h - 1}, S(kRadius),
            drag_over_ ? Blend(back, kGlow, 0.12) : back,
            drag_over_ ? kGlow : kBorder);
  ::SetBkMode(dc, TRANSPARENT);
  DrawHeader(dc);
  if (visible_.empty()) {
    DrawHint(dc);
    return;
  }
  const RECT body = BodyRect();
  const int saved = ::SaveDC(dc);
  ::IntersectClipRect(dc, body.left, body.top, body.right,
                      body.bottom + S(kShadow));
  for (int slot = 0; slot < static_cast<int>(visible_.size()); ++slot) {
    const RECT r = SlotRect(slot);
    if (r.bottom < body.top || r.top > body.bottom) continue;
    DrawCard(dc, slot);
  }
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
    DrawRound(dc, r, std::max(1, S(1)), kScrollBar, kScrollBar);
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
  COLORREF color = model_.empty() ? kHandleEmpty : kHandleRest;
  const uint64_t now = ::GetTickCount64();
  if (glow_until_ > now) {
    // A soft pulse after something arrived without opening the shelf.
    const double t = static_cast<double>(glow_until_ - now) / kGlowMs;
    color = Blend(kHandleRest, kGlow, t);
  }
  if (handle_hover_ || open_ || moving_ || drag_over_) color = kBlue;
  if (place_.open_pinned) color = Blend(color, kTeal, 0.5);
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
        case kTimerAnim:
          OnAnim();
          break;
        default:
          break;
      }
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
        OpenPanel(OpenReason::kHover);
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
      // Only while a card is being edited may the shelf be activated (it
      // needs the keyboard then).
      return edit_ != nullptr ? MA_ACTIVATE : MA_NOACTIVATE;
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
      if (edit_ != nullptr && reinterpret_cast<HWND>(lp) == edit_) {
        HDC dc = reinterpret_cast<HDC>(wp);
        ::SetTextColor(dc, kText);
        ::SetBkColor(dc, kWhite);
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
            cursor = IDC_HAND;  // click: pin on / off
            break;
          case Part::kText:
            cursor = IDC_IBEAM;  // click to edit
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
      if (id == 0 || id != down_id) return 0;
      switch (part) {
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
      break;
    case WM_RBUTTONUP: {
      if (anim_ || panel_drag_ != PanelDrag::kNone) return 0;
      HideTip();
      if (edit_ != nullptr) EndEdit(true);
      const POINT pt = {static_cast<short>(LOWORD(lp)),
                        static_cast<short>(HIWORD(lp))};
      const Hit hit = HitTest(pt);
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
