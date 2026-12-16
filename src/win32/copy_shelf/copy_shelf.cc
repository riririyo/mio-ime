#include "win32/copy_shelf/copy_shelf.h"

#include <windows.h>

#include <ole2.h>
#include <shellapi.h>
#include <shlobj.h>

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <iterator>
#include <map>
#include <memory>
#include <string>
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
#include "base/sakiyomi_process_names.h"
#include "win32/copy_shelf/copy_shelf_ipc.h"
#include "win32/copy_shelf/copy_shelf_model.h"

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")

namespace mozc {
namespace win32 {
namespace copy_shelf {
namespace {

constexpr wchar_t kHandleClass[] = L"SakiyomiCopyShelfHandle";
constexpr wchar_t kPanelClass[] = L"SakiyomiCopyShelfPanel";
constexpr wchar_t kShelfTitle[] = L"sakiyomi コピー棚";
constexpr char kPlaceFile[] = "copy_shelf_place.txt";
constexpr char kPinsFile[] = "copy_pins.tsv";

constexpr UINT kTrayMessage = WM_APP + 1;
constexpr UINT kDownloadMessage = WM_APP + 2;  // lParam: new std::wstring*
constexpr UINT kTrayId = 1;

constexpr UINT_PTR kTimerRetry = 1;      // clipboard busy: read again
constexpr UINT_PTR kTimerTick = 2;       // 250 ms while open / glowing
constexpr UINT_PTR kTimerFade = 3;       // 25 ms opacity steps
constexpr UINT_PTR kTimerFlash = 4;      // end of a card message
constexpr UINT_PTR kTimerWatch = 5;      // 2 s: full screen, top-most
constexpr UINT_PTR kTimerDownloads = 6;  // 1 s while downloads are pending

constexpr int kMaxReadRetries = 6;
constexpr uint64_t kLeaveDelayMs = 900;
constexpr uint64_t kGlowMs = 1600;
constexpr uint64_t kShowMinMs = 8000;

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

// Sizes at 96 DPI.
constexpr int kCardW = 372;
constexpr int kCardH = 52;
constexpr int kHeaderH = 36;
constexpr int kGap = 4;
constexpr int kShadow = 1;
constexpr int kButtonW = 40;  // hit areas are 40 x 44
constexpr int kButtonH = 44;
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
constexpr COLORREF kRed = RGB(0xE0, 0x45, 0x3A);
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

// A push pin seen from the side: a round head and a needle going down to the
// left. |filled| draws the head solid, otherwise only its outline.
void DrawPushPin(HDC dc, const RECT& box, int unit, COLORREF color,
                 bool filled) {
  const int cx = (box.left + box.right) / 2;
  const int cy = (box.top + box.bottom) / 2;
  const int r = std::max(3, unit * 5);
  const int hx = cx + unit * 2;
  const int hy = cy - unit * 2;
  HPEN needle = ::CreatePen(PS_SOLID, std::max(1, unit * 2), color);
  HGDIOBJ old_pen = ::SelectObject(dc, needle);
  ::MoveToEx(dc, hx, hy, nullptr);
  ::LineTo(dc, cx - unit * 6, cy + unit * 6);
  ::SelectObject(dc, old_pen);
  ::DeleteObject(needle);
  HBRUSH brush = ::CreateSolidBrush(filled ? color : kWhite);
  HPEN edge = ::CreatePen(PS_SOLID, std::max(1, unit * 2), color);
  HGDIOBJ ob = ::SelectObject(dc, brush);
  HGDIOBJ op = ::SelectObject(dc, edge);
  ::Ellipse(dc, hx - r, hy - r, hx + r + 1, hy + r + 1);
  ::SelectObject(dc, ob);
  ::SelectObject(dc, op);
  ::DeleteObject(brush);
  ::DeleteObject(edge);
}

// The "棚を画面に留める" button: a standing pin with a square head (a
// different shape from the round card pins).
void DrawStandPin(HDC dc, const RECT& box, int unit, COLORREF color,
                  bool filled) {
  const int cx = (box.left + box.right) / 2;
  const int cy = (box.top + box.bottom) / 2;
  const int half = std::max(3, unit * 5);
  HPEN needle = ::CreatePen(PS_SOLID, std::max(1, unit * 2), color);
  HGDIOBJ old_pen = ::SelectObject(dc, needle);
  ::MoveToEx(dc, cx, cy - unit * 2, nullptr);
  ::LineTo(dc, cx, cy + unit * 8);
  ::MoveToEx(dc, cx - half - unit * 2, cy + unit * 1, nullptr);
  ::LineTo(dc, cx + half + unit * 2 + 1, cy + unit * 1);
  ::SelectObject(dc, old_pen);
  ::DeleteObject(needle);
  HBRUSH brush = ::CreateSolidBrush(filled ? color : kWhite);
  HPEN edge = ::CreatePen(PS_SOLID, std::max(1, unit * 2), color);
  HGDIOBJ ob = ::SelectObject(dc, brush);
  HGDIOBJ op = ::SelectObject(dc, edge);
  ::RoundRect(dc, cx - half, cy - unit * 9, cx + half + 1, cy + unit * 1 + 1,
              unit * 3, unit * 3);
  ::SelectObject(dc, ob);
  ::SelectObject(dc, op);
  ::DeleteObject(brush);
  ::DeleteObject(edge);
}

void DrawCross(HDC dc, const RECT& box, int unit, COLORREF color) {
  HPEN pen = ::CreatePen(PS_SOLID, std::max(2, unit * 2), color);
  HGDIOBJ old_pen = ::SelectObject(dc, pen);
  const int cx = (box.left + box.right) / 2;
  const int cy = (box.top + box.bottom) / 2;
  const int d = unit * 6;
  ::MoveToEx(dc, cx - d, cy - d, nullptr);
  ::LineTo(dc, cx + d + 1, cy + d + 1);
  ::MoveToEx(dc, cx + d, cy - d, nullptr);
  ::LineTo(dc, cx - d - 1, cy + d + 1);
  ::SelectObject(dc, old_pen);
  ::DeleteObject(pen);
}

// ---------------------------------------------------------------------------
// The shelf.
// ---------------------------------------------------------------------------

class CopyShelf;
CopyShelf* g_shelf = nullptr;

enum class Part { kNone, kHeader, kKeepOpen, kBody, kRedPin, kBluePin, kClose };

struct Hit {
  int slot = -1;  // index into visible_ (cards), -1 for the header / none
  Part part = Part::kNone;
};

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
  void OnDragLeave();
  void OnDrop(IDataObject* data);

 private:
  static LRESULT CALLBACK HostProc(HWND, UINT, WPARAM, LPARAM);
  static LRESULT CALLBACK HandleProc(HWND, UINT, WPARAM, LPARAM);
  static LRESULT CALLBACK PanelProc(HWND, UINT, WPARAM, LPARAM);
  LRESULT OnHost(UINT msg, WPARAM wp, LPARAM lp);
  LRESULT OnHandle(UINT msg, WPARAM wp, LPARAM lp);
  LRESULT OnPanel(UINT msg, WPARAM wp, LPARAM lp);

  // Settings.
  void RefreshSettings();
  void ApplyEnabled(bool enabled);
  void SaveEnabled(bool enabled);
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
  void SyncBluePinsFromFile();
  void ToggleBluePin(uint64_t id);
  void ActivateCard(uint64_t id);
  void StartDrag(uint64_t id);
  std::vector<std::wstring> ExistingPaths(const ShelfCard& card) const;
  void Flash(uint64_t id, const wchar_t* text, bool ok);

  // Downloads.
  void ApplyDownloads(bool on);
  void OnDownloadFile(std::wstring path);
  void CheckDownloads();

  // Showing.
  void OpenPanel(OpenReason reason);
  void ClosePanel();
  void Layout();
  void OnTick();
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

  // Geometry of the panel (client coordinates).
  double Scale() const { return dpi_ / 96.0; }
  int S(int v) const { return static_cast<int>(v * Scale() + 0.5); }
  RECT HeaderRect() const;
  RECT KeepOpenRect() const;
  RECT SlotRect(int slot) const;
  RECT CloseRect(int slot) const;
  RECT BluePinRect(int slot) const;
  RECT RedPinRect(int slot) const;
  Hit HitTest(POINT pt) const;
  const ShelfCard* CardAtSlot(int slot) const;

  // Painting.
  void MakeFonts();
  void PaintPanel(HDC dc);
  void PaintHandle(HDC dc);
  void DrawHeader(HDC dc);
  void DrawHint(HDC dc);
  void DrawCard(HDC dc, int slot);

  // Tray and menus.
  void AddTrayIcon();
  void RemoveTrayIcon();
  HICON MakeTrayIcon() const;
  void ShowMenu(bool from_tray);
  void OpenSettings();

  HWND host_ = nullptr;
  HWND handle_ = nullptr;
  HWND panel_ = nullptr;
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
  bool in_drag_ = false;     // a card is being dragged out
  bool drag_over_ = false;   // something is being dragged over the shelf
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
  panel_ = ::CreateWindowExW(ex, kPanelClass, kShelfTitle, WS_POPUP, 0, 0, 0,
                             0, nullptr, nullptr, inst, nullptr);
  if (handle_ == nullptr || panel_ == nullptr) return false;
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
  for (HWND* w : {&panel_, &handle_, &host_}) {
    if (*w != nullptr) ::DestroyWindow(*w);
    *w = nullptr;
  }
  while (!visuals_.empty()) ForgetVisual(visuals_.begin()->first);
  for (HFONT* f : {&font_, &font_bold_, &font_small_, &font_count_}) {
    if (*f != nullptr) ::DeleteObject(*f);
    *f = nullptr;
  }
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

// --- Settings -----------------------------------------------------------------

void CopyShelf::RefreshSettings() {
  config::ConfigHandler::Reload();
  const auto config = config::ConfigHandler::GetSharedConfig();
  uint32_t seconds = config->run_with_you_copy_shelf_seconds();
  if (seconds != 0) seconds = std::clamp<uint32_t>(seconds, 5, 3600);
  seconds_ = seconds;
  exclude_apps_ = config->run_with_you_typing_history_exclude_apps();
  downloads_ = config->run_with_you_copy_shelf_downloads();
  const bool enabled = config->run_with_you_copy_shelf();
  if (enabled != enabled_) ApplyEnabled(enabled);
  ApplyDownloads(enabled_ && downloads_);
}

void CopyShelf::ApplyEnabled(bool enabled) {
  enabled_ = enabled;
  if (enabled) {
    if (!listening_) listening_ = ::AddClipboardFormatListener(host_) != FALSE;
  } else {
    if (listening_) {
      ::RemoveClipboardFormatListener(host_);
      listening_ = false;
    }
    ApplyDownloads(false);
    model_.Clear();
    AfterModelChange();
  }
  Layout();
}

void CopyShelf::SaveEnabled(bool enabled) {
  // Through the converter, as the settings dialog does, so that its copy of
  // the settings stays right. Only this one field changes.
  std::unique_ptr<client::ClientInterface> client =
      client::ClientFactory::NewClient();
  client->set_suppress_error_dialog(true);
  config::Config config;
  if (client->CheckVersionOrRestartServer() && client->GetConfig(&config)) {
    const config::Config before = config;
    config.set_run_with_you_copy_shelf(enabled);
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
  local.set_run_with_you_copy_shelf(enabled);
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
  uint64_t id = 0;
  if (!paths.empty()) {
    id = model_.AddFiles(paths, now);
  } else if (!text.empty()) {
    if (FocusLooksLikePassword()) return;
    id = model_.AddText(text, now);
  } else if (!dib.empty()) {
    id = model_.AddImage(std::move(dib), dib_info.width, dib_info.height, now);
  }
  if (id == 0) return;
  AfterModelChange();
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

void CopyShelf::SyncBluePinsFromFile() {
  std::vector<std::wstring> saved;
  const auto contents = FileUtil::GetContents(ProfilePath(kPinsFile));
  if (contents.ok()) {
    for (const std::string& line : ParsePinsFile(*contents)) {
      saved.push_back(TrimPinText(Utf8ToWide(line)));
    }
  }
  if (model_.SyncBluePins(saved)) AfterModelChange();
}

void CopyShelf::ToggleBluePin(uint64_t id) {
  const ShelfCard* card = model_.Find(id);
  if (card == nullptr || card->kind != CardKind::kText) return;
  const std::string text = WideToUtf8(TrimPinText(card->text));
  const bool pin = !card->blue_pin;
  if (pin && !CanBluePin(text)) {
    Flash(id, L"改行のある文や長い文は、ずっと保存できません", false);
    return;
  }
  const std::string path = ProfilePath(kPinsFile);
  const auto old_contents = FileUtil::GetContents(path);
  const std::string before = old_contents.ok() ? *old_contents : std::string();
  const std::string after =
      pin ? AddPinToFile(before, text) : RemovePinFromFile(before, text);
  bool ok = true;
  if (after != before) {
    if (ParsePinsFile(after).empty()) {
      ok = FileUtil::UnlinkIfExists(path).ok();
    } else {
      ok = WriteFileAtomically(path, after);
    }
  }
  if (!ok) {
    Flash(id, L"保存できませんでした", false);
    return;
  }
  model_.SetBluePin(id, pin);
  Flash(id, pin ? L"ずっと保存しました（変換候補にも出ます）"
                : L"ずっと保存をやめました",
        true);
  AfterModelChange();
}

void CopyShelf::Flash(uint64_t id, const wchar_t* text, bool ok) {
  flash_id_ = id;
  flash_text_ = text;
  flash_ok_ = ok;
  ::SetTimer(host_, kTimerFlash, ok ? 1200 : 2200, nullptr);
  if (panel_ != nullptr) ::InvalidateRect(panel_, nullptr, FALSE);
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

void CopyShelf::OnDragEnter() {
  drag_over_ = true;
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
                           now);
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
          id = model_.AddText(std::wstring(p, n), now);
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
        model_.AddFiles({p.path}, now, /*from_download=*/true) != 0) {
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

bool CopyShelf::CursorOverShelf() const {
  POINT pt;
  if (!::GetCursorPos(&pt)) return false;
  const int slack = S(kHandleGap) + S(4);
  RECT h = handle_rect_;
  ::InflateRect(&h, slack, slack);
  if (::PtInRect(&h, pt)) return true;
  if (panel_ != nullptr && ::IsWindowVisible(panel_)) {
    RECT p = panel_rect_;
    ::InflateRect(&p, slack, slack);
    if (::PtInRect(&p, pt)) return true;
  }
  return false;
}

void CopyShelf::Layout() {
  if (handle_ == nullptr || panel_ == nullptr) return;
  ShelfRect work;
  const HMONITOR monitor = MonitorForPlace(&work);
  const uint32_t dpi = DpiOfMonitor(monitor);
  if (dpi != dpi_ || font_ == nullptr) {
    dpi_ = dpi;
    MakeFonts();
  }
  const ShelfPlace place = EffectivePlace(work);
  edge_ = place.edge;
  const ShelfRect handle = HandleRect(place, work, S(kHandleLen),
                                      S(kHandleThick));

  // Which cards fit, newest first, then in drawing order.
  const int pad = S(8);
  const int slot_h = S(kCardH) + S(kGap);
  const int space = PanelSpace(handle, edge_, work, S(kHandleGap));
  const int fit =
      std::max(1, (space - 2 * pad - S(kHeaderH)) / std::max(1, slot_h));
  std::vector<uint64_t> newest_first;
  const auto& cards = model_.cards();
  for (auto it = cards.rbegin(); it != cards.rend(); ++it) {
    if (static_cast<int>(newest_first.size()) >= fit) break;
    newest_first.push_back(it->id);
  }
  // The newest card is the one nearest the handle.
  visible_ = newest_first;
  if (edge_ == Edge::kBottom) std::reverse(visible_.begin(), visible_.end());

  const int slots = std::max<int>(1, static_cast<int>(visible_.size()));
  const int width = S(kCardW) + 2 * pad;
  const int height = pad + S(kHeaderH) + slots * slot_h - S(kGap) + pad;
  const ShelfRect panel =
      PanelRect(handle, edge_, work, width, height, S(kHandleGap));

  const RECT new_handle = {handle.left, handle.top, handle.right,
                           handle.bottom};
  const RECT new_panel = {panel.left, panel.top, panel.right, panel.bottom};
  const bool handle_moved = !::EqualRect(&new_handle, &handle_rect_);
  const bool panel_moved = !::EqualRect(&new_panel, &panel_rect_);
  handle_rect_ = new_handle;
  panel_rect_ = new_panel;

  if (handle_moved) {
    ::SetWindowRgn(handle_,
                   ::CreateRoundRectRgn(0, 0, handle.width() + 1,
                                        handle.height() + 1,
                                        S(kHandleThick), S(kHandleThick)),
                   FALSE);
  }
  if (panel_moved) {
    ::SetWindowRgn(panel_,
                   ::CreateRoundRectRgn(0, 0, panel.width() + 1,
                                        panel.height() + 1, S(kRadius) * 2,
                                        S(kRadius) * 2),
                   FALSE);
  }

  const bool show_handle = enabled_ && !hidden_for_fullscreen_;
  const UINT flags = SWP_NOACTIVATE | SWP_NOOWNERZORDER;
  ::SetWindowPos(handle_, HWND_TOPMOST, handle.left, handle.top,
                 handle.width(), handle.height(),
                 flags | (show_handle ? SWP_SHOWWINDOW : SWP_HIDEWINDOW));
  // A shelf "pinned open" stays only while the shelf is on; when it is off
  // the panel shows only when asked for (the language bar, the tray).
  const bool show_panel = !hidden_for_fullscreen_ &&
                          (open_ || (place_.open_pinned && enabled_));
  if (show_panel) {
    panel_hiding_ = false;
    ::SetWindowPos(panel_, HWND_TOPMOST, panel.left, panel.top,
                   panel.width(), panel.height(), flags | SWP_SHOWWINDOW);
  } else if (hidden_for_fullscreen_) {
    panel_alpha_ = 0;
    ::SetLayeredWindowAttributes(panel_, 0, 0, LWA_ALPHA);
    ::ShowWindow(panel_, SW_HIDE);
  } else {
    // Moved now, hidden at the end of its fade.
    ::SetWindowPos(panel_, HWND_TOPMOST, panel.left, panel.top,
                   panel.width(), panel.height(), flags);
    panel_hiding_ = true;
  }
  ::InvalidateRect(handle_, nullptr, FALSE);
  ::InvalidateRect(panel_, nullptr, FALSE);
  StartFade();
}

void CopyShelf::OpenPanel(OpenReason reason) {
  if (hidden_for_fullscreen_ && reason != OpenReason::kShow) return;
  if (!enabled_ && reason != OpenReason::kShow && reason != OpenReason::kClick) {
    return;
  }
  if (hidden_for_fullscreen_) {
    hidden_for_fullscreen_ = false;  // asked for on purpose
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
    SyncBluePinsFromFile();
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
  open_ = false;
  retract_at_ = 0;
  hover_id_ = 0;
  hover_part_ = Part::kNone;
  Layout();
  UpdateTickTimer();
}

void CopyShelf::UpdateTickTimer() {
  const bool need = open_ || place_.open_pinned ||
                    glow_until_ > ::GetTickCount64() || handle_hover_;
  if (need) {
    ::SetTimer(host_, kTimerTick, 250, nullptr);
  } else {
    ::KillTimer(host_, kTimerTick);
  }
}

void CopyShelf::OnTick() {
  const uint64_t now = ::GetTickCount64();
  const bool over = CursorOverShelf();
  if (open_ && !place_.open_pinned) {
    const bool busy = over || drag_over_ || menu_open_ || in_drag_ ||
                      down_id_ != 0 || moving_;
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

void CopyShelf::OnWatch() {
  const bool full_screen = FullScreenAppActive();
  if (full_screen != hidden_for_fullscreen_) {
    hidden_for_fullscreen_ = full_screen;
    if (full_screen) open_ = false;
    Layout();
    return;
  }
  // Other top-most windows (a game overlay, the taskbar after Explorer
  // restarts) may have gone over the handle: put it on top again, without
  // activating anything.
  const auto reassert = [](HWND w, const RECT& r) {
    if (w == nullptr || !::IsWindowVisible(w)) return;
    const POINT center = {(r.left + r.right) / 2, (r.top + r.bottom) / 2};
    if (::WindowFromPoint(center) != w) {
      ::SetWindowPos(w, HWND_TOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE |
                         SWP_NOOWNERZORDER);
    }
  };
  reassert(handle_, handle_rect_);
  reassert(panel_, panel_rect_);
}

void CopyShelf::StartFade() {
  const bool over = CursorOverShelf();
  if (!enabled_ || hidden_for_fullscreen_) {
    handle_alpha_target_ = 0;
  } else if (handle_hover_ || open_ || place_.open_pinned || moving_ ||
             glow_until_ != 0 || drag_over_) {
    handle_alpha_target_ = kFullAlpha;
  } else if (model_.empty()) {
    handle_alpha_target_ = kHandleEmptyAlpha;
  } else {
    handle_alpha_target_ = kHandleRestAlpha;
  }
  if (panel_hiding_ || hidden_for_fullscreen_) {
    panel_alpha_target_ = 0;
  } else {
    panel_alpha_target_ = (over || drag_over_) ? kFullAlpha : kPanelRestAlpha;
  }
  if (handle_alpha_ != handle_alpha_target_ ||
      panel_alpha_ != panel_alpha_target_) {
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
  step(&panel_alpha_, panel_alpha_target_);
  ::SetLayeredWindowAttributes(handle_, 0, static_cast<BYTE>(handle_alpha_),
                               LWA_ALPHA);
  ::SetLayeredWindowAttributes(panel_, 0, static_cast<BYTE>(panel_alpha_),
                               LWA_ALPHA);
  if (panel_hiding_ && panel_alpha_ == 0) {
    ::ShowWindow(panel_, SW_HIDE);
    panel_hiding_ = false;
  }
  if (handle_alpha_ == handle_alpha_target_ &&
      panel_alpha_ == panel_alpha_target_) {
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

// --- Geometry -------------------------------------------------------------------------

RECT CopyShelf::HeaderRect() const {
  const int pad = S(8);
  const int w = panel_rect_.right - panel_rect_.left;
  return RECT{pad, pad, w - pad, pad + S(kHeaderH)};
}

RECT CopyShelf::KeepOpenRect() const {
  const RECT h = HeaderRect();
  return RECT{h.right - S(kButtonW), h.top, h.right, h.bottom};
}

RECT CopyShelf::SlotRect(int slot) const {
  const int pad = S(8);
  const int w = panel_rect_.right - panel_rect_.left;
  const int top = pad + S(kHeaderH) + slot * (S(kCardH) + S(kGap));
  return RECT{pad, top, w - pad, top + S(kCardH)};
}

RECT CopyShelf::CloseRect(int slot) const {
  const RECT r = SlotRect(slot);
  const int top = r.top + (S(kCardH) - S(kButtonH)) / 2;
  return RECT{r.right - S(kButtonW), top, r.right, top + S(kButtonH)};
}

RECT CopyShelf::BluePinRect(int slot) const {
  RECT r = CloseRect(slot);
  ::OffsetRect(&r, -S(kButtonW), 0);
  return r;
}

RECT CopyShelf::RedPinRect(int slot) const {
  RECT r = BluePinRect(slot);
  ::OffsetRect(&r, -S(kButtonW), 0);
  return r;
}

const ShelfCard* CopyShelf::CardAtSlot(int slot) const {
  if (slot < 0 || slot >= static_cast<int>(visible_.size())) return nullptr;
  return model_.Find(visible_[slot]);
}

Hit CopyShelf::HitTest(POINT pt) const {
  Hit hit;
  const RECT keep = KeepOpenRect();
  if (::PtInRect(&keep, pt)) {
    hit.part = Part::kKeepOpen;
    return hit;
  }
  const RECT header = HeaderRect();
  if (::PtInRect(&header, pt)) {
    hit.part = Part::kHeader;
    return hit;
  }
  for (int slot = 0; slot < static_cast<int>(visible_.size()); ++slot) {
    const RECT r = SlotRect(slot);
    if (!::PtInRect(&r, pt)) continue;
    const ShelfCard* card = CardAtSlot(slot);
    if (card == nullptr) return hit;
    hit.slot = slot;
    const RECT close = CloseRect(slot);
    const RECT blue = BluePinRect(slot);
    const RECT red = RedPinRect(slot);
    if (::PtInRect(&close, pt)) {
      hit.part = Part::kClose;
    } else if (card->kind == CardKind::kText && ::PtInRect(&blue, pt)) {
      hit.part = Part::kBluePin;
    } else if (::PtInRect(&red, pt)) {
      hit.part = Part::kRedPin;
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
  const int unit = std::max(1, S(1));
  RECT text = {h.left + S(6), h.top, h.right - S(kButtonW) - S(4), h.bottom};
  std::wstring label;
  COLORREF color = kText;
  HFONT font = font_bold_;
  // The meaning of the button under the mouse.
  const ShelfCard* hover_card =
      hover_id_ != 0 ? model_.Find(hover_id_) : nullptr;
  if (hover_part_ == Part::kKeepOpen) {
    label = place_.open_pinned ? L"棚を画面に留めています（押すと外す）"
                               : L"棚を画面に留める（開いたままにする）";
    color = kTeal;
    font = font_small_;
  } else if (hover_card != nullptr && hover_part_ == Part::kRedPin) {
    label = hover_card->red_pin ? L"この棚に留めています（押すと外す）"
                                : L"この棚に留める（再起動まで残ります）";
    color = kRed;
    font = font_small_;
  } else if (hover_card != nullptr && hover_part_ == Part::kBluePin) {
    if (hover_card->blue_pin) {
      label = L"ずっと保存しています（押すと外す）";
    } else if (!CanBluePin(WideToUtf8(TrimPinText(hover_card->text)))) {
      label = L"改行がある文や長い文はずっと保存できません";
    } else {
      label = L"ずっと保存（設定に残り、変換候補にも出ます）";
    }
    color = kBlue;
    font = font_small_;
  } else if (hover_card != nullptr && hover_part_ == Part::kClose) {
    label = L"閉じる";
    font = font_small_;
  } else if (hover_card != nullptr && hover_part_ == Part::kBody) {
    label = L"クリックでコピー、ドラッグで貼り付け先へ";
    font = font_small_;
    color = kSubText;
  } else {
    label = L"コピー棚";
    if (!model_.empty()) label += L"  " + std::to_wstring(model_.size());
    if (!enabled_) label += L"（オフ）";
  }
  ::SelectObject(dc, font);
  ::SetTextColor(dc, color);
  ::DrawTextW(dc, label.c_str(), static_cast<int>(label.size()), &text,
              DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS |
                  DT_NOPREFIX);
  const RECT keep = KeepOpenRect();
  const bool hot = hover_part_ == Part::kKeepOpen;
  DrawStandPin(dc, keep, unit,
               (place_.open_pinned || hot) ? kTeal : kQuiet,
               place_.open_pinned);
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
  RECT shadow = r;
  ::OffsetRect(&shadow, 0, S(kShadow));
  DrawRound(dc, shadow, S(kRadius), kShadowColor, kShadowColor);
  DrawRound(dc, r, S(kRadius), hover ? kHoverBg : kWhite,
            card->blue_pin ? Blend(kBorder, kBlue, 0.45)
                           : (card->red_pin ? Blend(kBorder, kRed, 0.45)
                                            : kBorder));

  auto it = visuals_.find(card->id);
  const CardVisual* v = it == visuals_.end() ? nullptr : &it->second;
  int left = r.left + S(12);
  if (card->kind == CardKind::kFiles && v != nullptr && v->icon != nullptr) {
    const int size = S(kIcon);
    const int top = r.top + (S(kCardH) - size) / 2;
    ::DrawIconEx(dc, left - S(2), top, v->icon, size, size, 0, nullptr,
                 DI_NORMAL);
    left += size + S(8);
  } else if (card->kind == CardKind::kImage && v != nullptr &&
             v->thumb != nullptr) {
    const int box = S(kThumb);
    const double k = std::min(static_cast<double>(box) / v->thumb_w,
                              static_cast<double>(box) / v->thumb_h);
    const int w = std::max(1, static_cast<int>(v->thumb_w * k));
    const int h = std::max(1, static_cast<int>(v->thumb_h * k));
    const int x = left - S(4) + (box - w) / 2;
    const int y = r.top + (S(kCardH) - h) / 2;
    HDC mem = ::CreateCompatibleDC(dc);
    HGDIOBJ old = ::SelectObject(mem, v->thumb);
    ::SetStretchBltMode(dc, HALFTONE);
    ::SetBrushOrgEx(dc, 0, 0, nullptr);
    ::StretchBlt(dc, x, y, w, h, mem, 0, 0, v->thumb_w, v->thumb_h, SRCCOPY);
    ::SelectObject(mem, old);
    ::DeleteDC(mem);
    left += box + S(4);
  }

  const int right = RedPinRect(slot).left - S(2);
  const int mid = r.top + S(kCardH) / 2;
  RECT title = {left, r.top + S(6), right, mid + S(2)};
  RECT sub = {left, mid + S(1), right, r.bottom - S(5)};

  std::wstring title_text;
  std::wstring sub_text;
  COLORREF sub_color = kSubText;
  switch (card->kind) {
    case CardKind::kText:
      title_text = MakeShelfPreview(card->text, 1, 120);
      if (title_text.empty()) title_text = L"（空白）";
      if (card->blue_pin) {
        sub_text = L"ずっと保存しています";
        sub_color = kBlue;
      } else if (card->red_pin) {
        sub_text = L"この棚に留めています";
        sub_color = kRed;
      } else if (card->long_text) {
        sub_text = L"長い文・" + std::to_wstring(card->text.size()) + L"文字";
      } else {
        sub_text = MakeShelfPreview(card->text, 2, 160);
        const size_t nl = sub_text.find(L'\n');
        sub_text = nl == std::wstring::npos
                       ? std::to_wstring(card->text.size()) + L"文字"
                       : sub_text.substr(nl + 1);
      }
      break;
    case CardKind::kFiles:
    case CardKind::kImage:
      if (v != nullptr) {
        title_text = v->title;
        sub_text = v->sub;
        if (v->missing) sub_color = kWarnText;
      }
      if (card->red_pin && (v == nullptr || !v->missing)) {
        sub_text = L"この棚に留めています・" + sub_text;
        sub_color = kRed;
      }
      break;
  }
  if (flash_id_ == card->id && !flash_text_.empty()) {
    sub_text = flash_text_;
    sub_color = flash_ok_ ? kTeal : kWarnText;
  }
  ::SelectObject(dc, font_);
  ::SetTextColor(dc, (v != nullptr && v->missing) ? kSubText : kText);
  ::DrawTextW(dc, title_text.c_str(), static_cast<int>(title_text.size()),
              &title,
              DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS |
                  DT_NOPREFIX);
  ::SelectObject(dc, font_small_);
  ::SetTextColor(dc, sub_color);
  ::DrawTextW(dc, sub_text.c_str(), static_cast<int>(sub_text.size()), &sub,
              DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS |
                  DT_NOPREFIX);

  // Buttons: red pin, blue pin (text only), close. Quiet until the mouse is
  // on the card, so that the shelf stays calm.
  const bool hot_red = hover && hover_part_ == Part::kRedPin;
  const bool hot_blue = hover && hover_part_ == Part::kBluePin;
  const bool hot_close = hover && hover_part_ == Part::kClose;
  if (card->red_pin || hover) {
    DrawPushPin(dc, RedPinRect(slot), unit,
                (card->red_pin || hot_red) ? kRed : kQuiet, card->red_pin);
  }
  if (card->kind == CardKind::kText && (card->blue_pin || hover)) {
    DrawPushPin(dc, BluePinRect(slot), unit,
                (card->blue_pin || hot_blue) ? kBlue : kQuiet,
                card->blue_pin);
  }
  DrawCross(dc, CloseRect(slot), unit,
            hot_close ? kText : (hover ? kQuiet : Blend(kQuiet, kWhite, 0.4)));
}

void CopyShelf::PaintPanel(HDC dc) {
  const int w = panel_rect_.right - panel_rect_.left;
  const int h = panel_rect_.bottom - panel_rect_.top;
  if (w <= 0 || h <= 0) return;
  HDC mem = ::CreateCompatibleDC(dc);
  HBITMAP bmp = ::CreateCompatibleBitmap(dc, w, h);
  HGDIOBJ old_bmp = ::SelectObject(mem, bmp);
  HGDIOBJ old_font = ::SelectObject(mem, font_);
  RECT all = {0, 0, w, h};
  const COLORREF back = RGB(0xF7, 0xF8, 0xFB);
  HBRUSH brush = ::CreateSolidBrush(back);
  ::FillRect(mem, &all, brush);
  ::DeleteObject(brush);
  DrawRound(mem, RECT{0, 0, w - 1, h - 1}, S(kRadius),
            drag_over_ ? Blend(back, kGlow, 0.12) : back,
            drag_over_ ? kGlow : kBorder);
  ::SetBkMode(mem, TRANSPARENT);
  DrawHeader(mem);
  if (visible_.empty()) {
    DrawHint(mem);
  } else {
    for (int slot = 0; slot < static_cast<int>(visible_.size()); ++slot) {
      DrawCard(mem, slot);
    }
  }
  ::BitBlt(dc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
  ::SelectObject(mem, old_font);
  ::SelectObject(mem, old_bmp);
  ::DeleteObject(bmp);
  ::DeleteDC(mem);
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
  add(kCmdHome, L"元の場所（右下）に戻す", false, place_.has_position);
  add(kCmdCloseAll, L"カードをすべて閉じる", false, !model_.empty());
  ::AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
  add(kCmdToggle, L"コピー棚を使う", enabled_, true);
  add(kCmdSettings, L"設定を開く…", false, true);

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
  ::DestroyMenu(menu);
  if (previous != nullptr && previous != host_ && ::IsWindow(previous) &&
      cmd != kCmdSettings) {
    ::SetForegroundWindow(previous);
  }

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
    case kCmdHome: {
      const bool pinned = place_.open_pinned;
      place_ = ShelfPlace();
      place_.open_pinned = pinned;
      SavePlace();
      Layout();
      break;
    }
    case kCmdCloseAll:
      model_.Clear();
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
    SyncBluePinsFromFile();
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

LRESULT CopyShelf::OnPanel(UINT msg, WPARAM wp, LPARAM lp) {
  switch (msg) {
    case WM_MOUSEACTIVATE:
      return MA_NOACTIVATE;
    case WM_ERASEBKGND:
      return 1;
    case WM_PAINT: {
      PAINTSTRUCT ps;
      HDC dc = ::BeginPaint(panel_, &ps);
      PaintPanel(dc);
      ::EndPaint(panel_, &ps);
      return 0;
    }
    case WM_MOUSEMOVE: {
      if (!panel_tracking_) {
        TRACKMOUSEEVENT tme = {sizeof(tme), TME_LEAVE, panel_, 0};
        panel_tracking_ = ::TrackMouseEvent(&tme) != FALSE;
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
      StartFade();
      if (down_id_ != 0 && down_part_ == Part::kBody && !in_drag_) {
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
      StartFade();
      return 0;
    case WM_LBUTTONDOWN: {
      const POINT pt = {static_cast<short>(LOWORD(lp)),
                        static_cast<short>(HIWORD(lp))};
      const Hit hit = HitTest(pt);
      const ShelfCard* card = CardAtSlot(hit.slot);
      down_part_ = hit.part;
      down_id_ = card == nullptr ? 0 : card->id;
      down_pt_ = pt;
      if (hit.part != Part::kNone && hit.part != Part::kHeader) {
        ::SetCapture(panel_);
      }
      return 0;
    }
    case WM_LBUTTONUP: {
      if (::GetCapture() == panel_) ::ReleaseCapture();
      const POINT pt = {static_cast<short>(LOWORD(lp)),
                        static_cast<short>(HIWORD(lp))};
      const Hit hit = HitTest(pt);
      const ShelfCard* card = CardAtSlot(hit.slot);
      const uint64_t id = card == nullptr ? 0 : card->id;
      const Part part = down_part_;
      const uint64_t down_id = down_id_;
      down_id_ = 0;
      down_part_ = Part::kNone;
      if (hit.part != part) return 0;
      if (part == Part::kKeepOpen) {
        place_.open_pinned = !place_.open_pinned;
        SavePlace();
        if (!place_.open_pinned) {
          retract_at_ = ::GetTickCount64() + kLeaveDelayMs;
          open_reason_ = OpenReason::kHover;
        }
        Layout();
        UpdateTickTimer();
        return 0;
      }
      if (id == 0 || id != down_id) return 0;
      switch (part) {
        case Part::kBody:
          ActivateCard(id);
          break;
        case Part::kRedPin:
          model_.SetRedPin(id, !card->red_pin);
          AfterModelChange();
          break;
        case Part::kBluePin:
          ToggleBluePin(id);
          break;
        case Part::kClose:
          model_.Remove(id);
          AfterModelChange();
          break;
        default:
          break;
      }
      return 0;
    }
    case WM_RBUTTONUP:
      ShowMenu(false);
      return 0;
    case WM_DPICHANGED:
      Layout();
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
