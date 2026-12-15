#include "renderer/win32/copy_shelf.h"

#include <windows.h>

#include <shellapi.h>
#include <shlobj.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <string>
#include <vector>

#include "base/process.h"
#include "config/config_handler.h"
#include "protocol/config.pb.h"
#include "renderer/win32/copy_shelf_model.h"
#include "renderer/win32/win32_dpi_util.h"

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")

namespace mozc {
namespace renderer {
namespace win32 {
namespace {

constexpr wchar_t kHostClass[] = L"SakiyomiCopyShelfHost";
constexpr wchar_t kShelfClass[] = L"SakiyomiCopyShelf";
constexpr wchar_t kMutexName[] = L"Local\\SakiyomiCopyShelf";
constexpr UINT kTrayMessage = WM_APP + 1;
constexpr UINT kTrayId = 1;
constexpr UINT_PTR kTimerRetry = 1;
constexpr UINT_PTR kTimerTick = 2;
constexpr UINT_PTR kTimerFlash = 3;
constexpr UINT_PTR kTimerFade = 4;
// Opacity (0-255) at rest, and the steps of the fade-in / hover change.
constexpr int kRestAlpha = 224;  // about 88%
constexpr int kFullAlpha = 255;
constexpr int kFadeStep = 32;
constexpr int kMaxReadRetries = 6;
constexpr UINT kCmdToggle = 1;
constexpr UINT kCmdCloseAll = 2;
constexpr UINT kCmdSettings = 3;

// Sizes at 96 DPI.
constexpr int kCardW = 340;
constexpr int kCardH = 52;
constexpr int kGap = 4;
constexpr int kMargin = 12;
constexpr int kShadow = 1;
constexpr int kButton = 44;     // touch target (height; close is also 44 wide)
constexpr int kPinW = 60;
constexpr int kRadius = 10;

constexpr COLORREF kBlue = RGB(0x2F, 0x5B, 0xEA);
constexpr COLORREF kText = RGB(0x4B, 0x52, 0x63);      // muted
constexpr COLORREF kSubText = RGB(0x8A, 0x91, 0xA1);
constexpr COLORREF kQuiet = RGB(0xB4, 0xBA, 0xC7);     // idle buttons
constexpr COLORREF kBorder = RGB(0xE3, 0xE7, 0xF0);    // thin, light
constexpr COLORREF kShadowColor = RGB(0xEE, 0xF0, 0xF6);  // very soft
constexpr COLORREF kWhite = RGB(0xFF, 0xFF, 0xFF);
constexpr COLORREF kHoverBg = RGB(0xF2, 0xF5, 0xFF);

COLORREF Blend(COLORREF from, COLORREF to, double t) {
  const auto mix = [t](int a, int b) {
    return static_cast<int>(a + (b - a) * t + 0.5);
  };
  return RGB(mix(GetRValue(from), GetRValue(to)),
             mix(GetGValue(from), GetGValue(to)),
             mix(GetBValue(from), GetBValue(to)));
}

// ---------------------------------------------------------------------------
// OLE drag source: CF_UNICODETEXT + CF_TEXT.
// ---------------------------------------------------------------------------

class TextDataObject : public IDataObject {
 public:
  explicit TextDataObject(std::wstring text) : text_(std::move(text)) {}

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
    if (!(fmt->tymed & TYMED_HGLOBAL)) return DV_E_TYMED;
    HGLOBAL mem = nullptr;
    if (fmt->cfFormat == CF_UNICODETEXT) {
      const size_t bytes = (text_.size() + 1) * sizeof(wchar_t);
      mem = ::GlobalAlloc(GMEM_MOVEABLE, bytes);
      if (mem == nullptr) return E_OUTOFMEMORY;
      void* p = ::GlobalLock(mem);
      if (p == nullptr) {
        ::GlobalFree(mem);
        return E_OUTOFMEMORY;
      }
      std::memcpy(p, text_.c_str(), bytes);
      ::GlobalUnlock(mem);
    } else if (fmt->cfFormat == CF_TEXT) {
      const int n = ::WideCharToMultiByte(CP_ACP, 0, text_.c_str(), -1,
                                          nullptr, 0, nullptr, nullptr);
      if (n <= 0) return E_FAIL;
      mem = ::GlobalAlloc(GMEM_MOVEABLE, static_cast<SIZE_T>(n));
      if (mem == nullptr) return E_OUTOFMEMORY;
      char* p = static_cast<char*>(::GlobalLock(mem));
      if (p == nullptr) {
        ::GlobalFree(mem);
        return E_OUTOFMEMORY;
      }
      ::WideCharToMultiByte(CP_ACP, 0, text_.c_str(), -1, p, n, nullptr,
                            nullptr);
      ::GlobalUnlock(mem);
    } else {
      return DV_E_FORMATETC;
    }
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
    if (fmt->cfFormat != CF_UNICODETEXT && fmt->cfFormat != CF_TEXT) {
      return DV_E_FORMATETC;
    }
    if (!(fmt->tymed & TYMED_HGLOBAL)) return DV_E_TYMED;
    return S_OK;
  }
  STDMETHODIMP GetCanonicalFormatEtc(FORMATETC*, FORMATETC* out) override {
    if (out != nullptr) out->ptd = nullptr;
    return E_NOTIMPL;
  }
  STDMETHODIMP SetData(FORMATETC*, STGMEDIUM*, BOOL) override {
    return E_NOTIMPL;
  }
  STDMETHODIMP EnumFormatEtc(DWORD direction, IEnumFORMATETC** out) override {
    if (out == nullptr) return E_POINTER;
    if (direction != DATADIR_GET) return E_NOTIMPL;
    FORMATETC formats[2] = {
        {CF_UNICODETEXT, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL},
        {CF_TEXT, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL}};
    return ::SHCreateStdEnumFmtEtc(2, formats, out);
  }
  STDMETHODIMP DAdvise(FORMATETC*, DWORD, IAdviseSink*, DWORD*) override {
    return OLE_E_ADVISENOTSUPPORTED;
  }
  STDMETHODIMP DUnadvise(DWORD) override { return OLE_E_ADVISENOTSUPPORTED; }
  STDMETHODIMP EnumDAdvise(IEnumSTATDATA**) override {
    return OLE_E_ADVISENOTSUPPORTED;
  }

 private:
  virtual ~TextDataObject() = default;
  ULONG refs_ = 1;
  std::wstring text_;
};

class TextDropSource : public IDropSource {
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
  virtual ~TextDropSource() = default;
  ULONG refs_ = 1;
};

// ---------------------------------------------------------------------------
// The shelf.
// ---------------------------------------------------------------------------

enum class Part { kNone, kBody, kPin, kClose };

struct Hit {
  size_t index = static_cast<size_t>(-1);
  Part part = Part::kNone;
};

class CopyShelf {
 public:
  bool Create();
  void Destroy();

 private:
  static LRESULT CALLBACK HostProc(HWND, UINT, WPARAM, LPARAM);
  static LRESULT CALLBACK ShelfProc(HWND, UINT, WPARAM, LPARAM);
  LRESULT OnHost(UINT msg, WPARAM wp, LPARAM lp);
  LRESULT OnShelf(UINT msg, WPARAM wp, LPARAM lp);

  // Settings.
  void RefreshSettings();
  void SetEnabled(bool enabled);
  void SaveEnabled(bool enabled);

  // Clipboard.
  void OnClipboardUpdate();
  bool ReadClipboard(std::wstring* text, bool* skip);
  bool FocusLooksLikePassword() const;
  void CopyToClipboard(const std::wstring& text);

  // Cards and window.
  void Relayout();
  void UpdateTimers();
  void OnTick();
  bool FullScreenAppActive() const;
  RECT ComputePlacement(int width, int height, uint32_t* dpi) const;
  double Scale() const { return dpi_ / 96.0; }
  int S(int v) const { return static_cast<int>(v * Scale() + 0.5); }
  RECT CardRect(size_t index) const;  // client coordinates
  RECT PinRect(size_t index) const;
  RECT CloseRect(size_t index) const;
  Hit HitTest(POINT pt) const;
  void Paint(HDC dc);
  void DrawCard(HDC dc, size_t index);
  void StartDrag(size_t index);
  void ShowTrayMenu();
  void AddTrayIcon();
  void RemoveTrayIcon();
  HICON MakeTrayIcon() const;
  void MakeFonts();
  void ApplyAlpha();
  void UpdateAlphaTarget();

  HWND host_ = nullptr;
  HWND shelf_ = nullptr;
  HANDLE mutex_ = nullptr;
  bool enabled_ = true;
  bool listening_ = false;
  bool tray_added_ = false;
  bool in_drag_ = false;
  bool hidden_for_fullscreen_ = false;
  bool tracking_leave_ = false;
  int read_retries_ = 0;
  DWORD ignore_seq_ = 0;
  uint32_t dpi_ = 96;
  uint64_t flash_id_ = 0;
  int alpha_ = 0;
  int alpha_target_ = kRestAlpha;
  uint64_t hover_id_ = 0;
  Part hover_part_ = Part::kNone;
  uint64_t down_id_ = 0;
  Part down_part_ = Part::kNone;
  POINT down_pt_ = {0, 0};
  RECT shelf_rect_ = {0, 0, 0, 0};
  UINT taskbar_created_msg_ = 0;
  ShelfModel model_;
  HFONT font_ = nullptr;
  HFONT font_bold_ = nullptr;
  HFONT font_small_ = nullptr;
  UINT fmt_exclude_ = 0;
  UINT fmt_can_include_ = 0;
  UINT fmt_can_upload_ = 0;
};

CopyShelf* g_shelf = nullptr;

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

void CopyShelf::MakeFonts() {
  if (font_ != nullptr) ::DeleteObject(font_);
  if (font_bold_ != nullptr) ::DeleteObject(font_bold_);
  if (font_small_ != nullptr) ::DeleteObject(font_small_);
  static const wchar_t* face = PickFontFace();
  const auto make = [&](int px, int weight) {
    return ::CreateFontW(-S(px), 0, 0, 0, weight, FALSE, FALSE, FALSE,
                         DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                         CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                         DEFAULT_PITCH | FF_DONTCARE, face);
  };
  font_ = make(13, FW_NORMAL);
  font_bold_ = make(12, FW_BOLD);
  font_small_ = make(12, FW_NORMAL);
}

bool CopyShelf::Create() {
  mutex_ = ::CreateMutexW(nullptr, FALSE, kMutexName);
  if (mutex_ == nullptr) return false;
  if (::GetLastError() == ERROR_ALREADY_EXISTS) {
    ::CloseHandle(mutex_);
    mutex_ = nullptr;
    return false;
  }
  const HINSTANCE inst = ::GetModuleHandleW(nullptr);
  WNDCLASSEXW wc = {};
  wc.cbSize = sizeof(wc);
  wc.hInstance = inst;
  wc.lpfnWndProc = &CopyShelf::HostProc;
  wc.lpszClassName = kHostClass;
  ::RegisterClassExW(&wc);
  WNDCLASSEXW sc = {};
  sc.cbSize = sizeof(sc);
  sc.hInstance = inst;
  sc.lpfnWndProc = &CopyShelf::ShelfProc;
  sc.lpszClassName = kShelfClass;
  sc.hCursor = ::LoadCursorW(nullptr, IDC_ARROW);
  ::RegisterClassExW(&sc);

  fmt_exclude_ =
      ::RegisterClipboardFormatW(L"ExcludeClipboardContentFromMonitorProcessing");
  fmt_can_include_ = ::RegisterClipboardFormatW(L"CanIncludeInClipboardHistory");
  fmt_can_upload_ = ::RegisterClipboardFormatW(L"CanUploadToCloudClipboard");
  taskbar_created_msg_ = ::RegisterWindowMessageW(L"TaskbarCreated");

  // A hidden top-level window (not message-only, so that the tray icon and
  // the "TaskbarCreated" broadcast work).
  host_ = ::CreateWindowExW(WS_EX_TOOLWINDOW, kHostClass, L"sakiyomi copy shelf",
                            WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, inst, this);
  if (host_ == nullptr) return false;
  shelf_ = ::CreateWindowExW(
      WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_LAYERED,
      kShelfClass,
      L"サキヨミ コピー棚", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, inst, this);
  if (shelf_ == nullptr) return false;
  ::SetLayeredWindowAttributes(shelf_, 0, 0, LWA_ALPHA);

  RefreshSettings();
  AddTrayIcon();
  if (enabled_) {
    listening_ = ::AddClipboardFormatListener(host_) != FALSE;
  }
  return true;
}

void CopyShelf::Destroy() {
  RemoveTrayIcon();
  if (listening_ && host_ != nullptr) {
    ::RemoveClipboardFormatListener(host_);
    listening_ = false;
  }
  if (shelf_ != nullptr) ::DestroyWindow(shelf_);
  if (host_ != nullptr) ::DestroyWindow(host_);
  shelf_ = host_ = nullptr;
  for (HFONT* f : {&font_, &font_bold_, &font_small_}) {
    if (*f != nullptr) ::DeleteObject(*f);
    *f = nullptr;
  }
  if (mutex_ != nullptr) ::CloseHandle(mutex_);
  mutex_ = nullptr;
}

LRESULT CALLBACK CopyShelf::HostProc(HWND hwnd, UINT msg, WPARAM wp,
                                     LPARAM lp) {
  if (g_shelf != nullptr && g_shelf->host_ == hwnd) {
    return g_shelf->OnHost(msg, wp, lp);
  }
  return ::DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT CALLBACK CopyShelf::ShelfProc(HWND hwnd, UINT msg, WPARAM wp,
                                      LPARAM lp) {
  if (g_shelf != nullptr && g_shelf->shelf_ == hwnd) {
    return g_shelf->OnShelf(msg, wp, lp);
  }
  // Messages sent during CreateWindowEx, before |shelf_| is assigned.
  return ::DefWindowProcW(hwnd, msg, wp, lp);
}

// --- Settings -------------------------------------------------------------

void CopyShelf::RefreshSettings() {
  config::ConfigHandler::Reload();
  const auto config = config::ConfigHandler::GetSharedConfig();
  const bool enabled = config->run_with_you_copy_shelf();
  const uint32_t seconds = config->run_with_you_copy_shelf_seconds();
  model_.SetFadeMs(static_cast<uint64_t>(seconds) * 1000);
  if (enabled != enabled_ || host_ == nullptr) {
    enabled_ = enabled;
  }
}

void CopyShelf::SetEnabled(bool enabled) {
  enabled_ = enabled;
  if (enabled) {
    if (!listening_) listening_ = ::AddClipboardFormatListener(host_) != FALSE;
  } else {
    if (listening_) {
      ::RemoveClipboardFormatListener(host_);
      listening_ = false;
    }
    model_.Clear();
    Relayout();
  }
}

void CopyShelf::SaveEnabled(bool enabled) {
  config::Config config = config::ConfigHandler::GetCopiedConfig();
  config.set_run_with_you_copy_shelf(enabled);
  config::ConfigHandler::SetConfig(config);
}

// --- Clipboard ------------------------------------------------------------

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

// Returns false if the clipboard could not be opened (try again later).
bool CopyShelf::ReadClipboard(std::wstring* text, bool* skip) {
  *skip = false;
  if (!::OpenClipboard(host_)) return false;
  ClipboardPrivacyMarks marks;
  const auto read_dword = [](UINT format, uint32_t* value) {
    HANDLE h = ::GetClipboardData(format);
    if (h == nullptr) return;
    if (::GlobalSize(h) < sizeof(DWORD)) return;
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
    *skip = true;
    ::CloseClipboard();
    return true;
  }
  if (::IsClipboardFormatAvailable(CF_UNICODETEXT)) {
    HANDLE h = ::GetClipboardData(CF_UNICODETEXT);
    if (h != nullptr) {
      const SIZE_T bytes = ::GlobalSize(h);
      const wchar_t* p = static_cast<const wchar_t*>(::GlobalLock(h));
      if (p != nullptr) {
        const size_t max_chars = bytes / sizeof(wchar_t);
        size_t n = 0;
        while (n < max_chars && p[n] != L'\0') ++n;
        text->assign(p, n);
        ::GlobalUnlock(h);
      }
    }
  }
  ::CloseClipboard();
  return true;
}

void CopyShelf::OnClipboardUpdate() {
  ::KillTimer(host_, kTimerRetry);
  if (::GetClipboardSequenceNumber() == ignore_seq_) return;  // our own copy
  RefreshSettings();
  if (!enabled_) {
    SetEnabled(false);
    return;
  }
  std::wstring text;
  bool skip = false;
  if (!ReadClipboard(&text, &skip)) {
    if (++read_retries_ <= kMaxReadRetries) {
      ::SetTimer(host_, kTimerRetry, 40, nullptr);
    }
    return;
  }
  read_retries_ = 0;
  if (skip || text.empty()) return;
  if (FocusLooksLikePassword()) return;
  model_.Add(text, ::GetTickCount64());
  Relayout();
}

void CopyShelf::CopyToClipboard(const std::wstring& text) {
  if (!::OpenClipboard(host_)) return;
  ::EmptyClipboard();
  const size_t bytes = (text.size() + 1) * sizeof(wchar_t);
  HGLOBAL mem = ::GlobalAlloc(GMEM_MOVEABLE, bytes);
  if (mem != nullptr) {
    void* p = ::GlobalLock(mem);
    if (p != nullptr) {
      std::memcpy(p, text.c_str(), bytes);
      ::GlobalUnlock(mem);
      if (::SetClipboardData(CF_UNICODETEXT, mem) == nullptr) {
        ::GlobalFree(mem);
      }
    } else {
      ::GlobalFree(mem);
    }
  }
  ::CloseClipboard();
  ignore_seq_ = ::GetClipboardSequenceNumber();
}

// --- Placement and layout -------------------------------------------------

RECT CopyShelf::ComputePlacement(int width, int height, uint32_t* dpi) const {
  // Use the monitor that has the taskbar (the shelf sits above the
  // notification area), and its work area, which already excludes the taskbar.
  APPBARDATA abd = {};
  abd.cbSize = sizeof(abd);
  HMONITOR monitor = nullptr;
  bool autohide = false;
  if (::SHAppBarMessage(ABM_GETTASKBARPOS, &abd)) {
    monitor = ::MonitorFromRect(&abd.rc, MONITOR_DEFAULTTOPRIMARY);
    APPBARDATA state = {};
    state.cbSize = sizeof(state);
    autohide = (::SHAppBarMessage(ABM_GETSTATE, &state) & ABS_AUTOHIDE) != 0;
  } else {
    const POINT origin = {0, 0};
    monitor = ::MonitorFromPoint(origin, MONITOR_DEFAULTTOPRIMARY);
  }
  MONITORINFO mi = {};
  mi.cbSize = sizeof(mi);
  ::GetMonitorInfoW(monitor, &mi);
  const RECT work = mi.rcWork;
  if (dpi != nullptr) {
    *dpi = GetDpiForPoint((work.left + work.right) / 2,
                          (work.top + work.bottom) / 2);
  }
  const int margin = S(kMargin);
  // An auto-hidden taskbar is not part of the work area: keep clear of it.
  const int extra = autohide ? S(8) : 0;
  RECT r;
  r.right = work.right - margin;
  r.left = r.right - width;
  r.bottom = work.bottom - margin - extra;
  r.top = r.bottom - height;
  if (r.top < work.top) r.top = work.top;
  return r;
}

RECT CopyShelf::CardRect(size_t index) const {
  const int step = S(kCardH) + S(kGap);
  RECT r;
  r.left = 0;
  r.right = S(kCardW);
  r.top = static_cast<int>(index) * step;
  r.bottom = r.top + S(kCardH);
  return r;
}

RECT CopyShelf::CloseRect(size_t index) const {
  const RECT c = CardRect(index);
  RECT r;
  r.right = c.right - S(8);
  r.left = r.right - S(kButton);
  r.top = c.top + (S(kCardH) - S(kButton)) / 2;
  r.bottom = r.top + S(kButton);
  return r;
}

RECT CopyShelf::PinRect(size_t index) const {
  const RECT close = CloseRect(index);
  RECT r;
  r.right = close.left - S(4);
  r.left = r.right - S(kPinW);
  r.top = close.top;
  r.bottom = close.bottom;
  return r;
}

Hit CopyShelf::HitTest(POINT pt) const {
  Hit hit;
  const size_t n = model_.cards().size();
  for (size_t i = 0; i < n; ++i) {
    const RECT c = CardRect(i);
    if (!::PtInRect(&c, pt)) continue;
    hit.index = i;
    const RECT close = CloseRect(i);
    const RECT pin = PinRect(i);
    if (::PtInRect(&close, pt)) {
      hit.part = Part::kClose;
    } else if (::PtInRect(&pin, pt)) {
      hit.part = Part::kPin;
    } else {
      hit.part = Part::kBody;
    }
    return hit;
  }
  return hit;
}

bool CopyShelf::FullScreenAppActive() const {
  QUERY_USER_NOTIFICATION_STATE state = QUNS_ACCEPTS_NOTIFICATIONS;
  if (FAILED(::SHQueryUserNotificationState(&state))) return false;
  return state == QUNS_BUSY || state == QUNS_RUNNING_D3D_FULL_SCREEN ||
         state == QUNS_PRESENTATION_MODE;
}

void CopyShelf::ApplyAlpha() {
  if (shelf_ != nullptr) {
    ::SetLayeredWindowAttributes(shelf_, 0, static_cast<BYTE>(alpha_),
                                 LWA_ALPHA);
  }
}

// Soft at rest; fully opaque while the mouse is over a card or a card is
// being dragged. The change is a short fade, never a jump.
void CopyShelf::UpdateAlphaTarget() {
  alpha_target_ = (hover_id_ != 0 || in_drag_) ? kFullAlpha : kRestAlpha;
  if (alpha_ != alpha_target_ && host_ != nullptr) {
    ::SetTimer(host_, kTimerFade, 25, nullptr);
  }
}

void CopyShelf::UpdateTimers() {
  if (model_.cards().empty()) {
    ::KillTimer(host_, kTimerTick);
  } else {
    ::SetTimer(host_, kTimerTick, 500, nullptr);
  }
}

void CopyShelf::Relayout() {
  const size_t n = model_.cards().size();
  UpdateTimers();
  if (n == 0) {
    ::ShowWindow(shelf_, SW_HIDE);
    return;
  }
  uint32_t dpi = 96;
  // First call with a nominal size to learn the DPI, then the real size.
  ComputePlacement(0, 0, &dpi);
  if (dpi != dpi_ || font_ == nullptr) {
    dpi_ = dpi;
    MakeFonts();
  }
  const int width = S(kCardW);
  const int height = static_cast<int>(n) * S(kCardH) +
                     static_cast<int>(n - 1) * S(kGap) + S(kShadow);
  const RECT r = ComputePlacement(width, height, nullptr);
  shelf_rect_ = r;

  // Round-cornered region for every card (plus its shadow line).
  HRGN region = ::CreateRectRgn(0, 0, 0, 0);
  for (size_t i = 0; i < n; ++i) {
    const RECT c = CardRect(i);
    HRGN one = ::CreateRoundRectRgn(c.left, c.top, c.right + 1,
                                    c.bottom + S(kShadow) + 1, S(kRadius) * 2,
                                    S(kRadius) * 2);
    ::CombineRgn(region, region, one, RGN_OR);
    ::DeleteObject(one);
  }
  ::SetWindowRgn(shelf_, region, FALSE);  // the system owns |region| now.

  hidden_for_fullscreen_ = FullScreenAppActive();
  // A shelf that appears fades in softly (no sliding or bouncing).
  if (!hidden_for_fullscreen_ && !::IsWindowVisible(shelf_)) {
    alpha_ = 0;
    ApplyAlpha();
    alpha_target_ = kRestAlpha;
    ::SetTimer(host_, kTimerFade, 25, nullptr);
  }
  const UINT flags = SWP_NOACTIVATE |
                     (hidden_for_fullscreen_ ? SWP_HIDEWINDOW : SWP_SHOWWINDOW);
  ::SetWindowPos(shelf_, HWND_TOPMOST, r.left, r.top, r.right - r.left,
                 r.bottom - r.top, flags);
  ::InvalidateRect(shelf_, nullptr, FALSE);
}

void CopyShelf::OnTick() {
  const uint64_t now = ::GetTickCount64();
  if (!in_drag_) {
    if (hover_id_ != 0) model_.Touch(hover_id_, now);
    if (model_.Expire(now)) {
      Relayout();
      return;
    }
  }
  const bool fullscreen = FullScreenAppActive();
  if (fullscreen != hidden_for_fullscreen_) {
    Relayout();
    return;
  }
  // Follow taskbar / resolution changes and redraw the fading cards.
  uint32_t dpi = 96;
  const size_t n = model_.cards().size();
  if (n > 0) {
    const int width = S(kCardW);
    const int height = static_cast<int>(n) * S(kCardH) +
                       static_cast<int>(n - 1) * S(kGap) + S(kShadow);
    const RECT r = ComputePlacement(width, height, &dpi);
    if (dpi != dpi_ || !::EqualRect(&r, &shelf_rect_)) {
      Relayout();
      return;
    }
  }
  if (!hidden_for_fullscreen_) ::InvalidateRect(shelf_, nullptr, FALSE);
}

// --- Painting -------------------------------------------------------------

void CopyShelf::Paint(HDC dc) {
  RECT client;
  ::GetClientRect(shelf_, &client);
  const int w = client.right - client.left;
  const int h = client.bottom - client.top;
  HDC mem = ::CreateCompatibleDC(dc);
  HBITMAP bmp = ::CreateCompatibleBitmap(dc, w, h);
  HGDIOBJ old_bmp = ::SelectObject(mem, bmp);
  HBRUSH bg = ::CreateSolidBrush(kBlue);
  ::FillRect(mem, &client, bg);
  ::DeleteObject(bg);
  ::SetBkMode(mem, TRANSPARENT);
  for (size_t i = 0; i < model_.cards().size(); ++i) DrawCard(mem, i);
  ::BitBlt(dc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
  ::SelectObject(mem, old_bmp);
  ::DeleteObject(bmp);
  ::DeleteDC(mem);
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

void CopyShelf::DrawCard(HDC dc, size_t index) {
  const ShelfCard& card = model_.cards()[index];
  const uint64_t now = ::GetTickCount64();
  const double fade = model_.FadeFraction(card, now) * 0.75;
  const bool hover = hover_id_ == card.id;
  const bool flash = flash_id_ == card.id;
  const RECT c = CardRect(index);

  // Shadow line, then the card.
  RECT shadow = c;
  shadow.top += S(kShadow);
  shadow.bottom += S(kShadow);
  DrawRound(dc, shadow, S(kRadius), kShadowColor, kShadowColor);
  const COLORREF face =
      flash ? kBlue : Blend(hover ? kHoverBg : kWhite, kWhite, fade);
  const COLORREF border = Blend(card.pinned ? kBlue : kBorder, kWhite, fade);
  DrawRound(dc, c, S(kRadius), face, border);

  const RECT pin = PinRect(index);
  const RECT close = CloseRect(index);

  if (flash) {
    RECT r = c;
    ::SelectObject(dc, font_bold_);
    ::SetTextColor(dc, kWhite);
    ::DrawTextW(dc, L"コピーしました", -1, &r,
                DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    return;
  }

  // Text (first two lines, ellipsized).
  std::wstring preview;
  if (card.long_text) {
    wchar_t head[64];
    std::swprintf(head, 64, L"長い文（%zu文字）\n", card.text.size());
    preview = head + MakeShelfPreview(card.text, 1, 80);
  } else {
    preview = MakeShelfPreview(card.text);
  }
  if (preview.empty()) preview = L"（空白）";
  RECT tr;
  tr.left = c.left + S(14);
  tr.top = c.top + S(7);
  tr.right = pin.left - S(8);
  tr.bottom = c.bottom - S(7);
  ::SelectObject(dc, font_);
  ::SetTextColor(dc, Blend(card.long_text ? kSubText : kText, kWhite, fade));
  ::DrawTextW(dc, preview.c_str(), -1, &tr,
              DT_LEFT | DT_TOP | DT_WORDBREAK | DT_END_ELLIPSIS |
                  DT_NOPREFIX | DT_EDITCONTROL);

  // Pin button: a labelled button so that it is clear at a glance.
  const bool pin_hover = hover && hover_part_ == Part::kPin;
  const bool close_hover = hover && hover_part_ == Part::kClose;
  RECT pr = pin;
  ::InflateRect(&pr, 0, 0);
  // Quiet until the mouse is over the card (the 44 px hit areas stay).
  const COLORREF pin_fill = card.pinned ? kBlue : (pin_hover ? kHoverBg : kWhite);
  const COLORREF pin_edge = (card.pinned || hover) ? kBlue : kWhite;
  DrawRound(dc, pr, S(8), Blend(pin_fill, kWhite, fade),
            Blend(pin_edge, kWhite, fade));
  ::SelectObject(dc, font_bold_);
  ::SetTextColor(dc, Blend(card.pinned ? kWhite : (hover ? kBlue : kQuiet),
                           kWhite, fade));
  ::DrawTextW(dc, card.pinned ? L"固定中" : L"固定", -1, &pr,
              DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

  // Close button: a bold cross.
  RECT cr = close;
  if (close_hover) {
    DrawRound(dc, cr, S(8), Blend(RGB(0xE8, 0xEB, 0xF3), kWhite, fade),
              Blend(RGB(0xE8, 0xEB, 0xF3), kWhite, fade));
  }
  HPEN pen = ::CreatePen(PS_SOLID, std::max(2, S(2)),
                         Blend(hover ? kSubText : kQuiet, kWhite, fade));
  HGDIOBJ old_pen = ::SelectObject(dc, pen);
  const int cx = (cr.left + cr.right) / 2;
  const int cy = (cr.top + cr.bottom) / 2;
  const int d = S(7);
  ::MoveToEx(dc, cx - d, cy - d, nullptr);
  ::LineTo(dc, cx + d + 1, cy + d + 1);
  ::MoveToEx(dc, cx + d, cy - d, nullptr);
  ::LineTo(dc, cx - d - 1, cy + d + 1);
  ::SelectObject(dc, old_pen);
  ::DeleteObject(pen);
}

// --- Mouse, drag, flash ----------------------------------------------------

void CopyShelf::StartDrag(size_t index) {
  if (index >= model_.cards().size()) return;
  const std::wstring text = model_.cards()[index].text;
  IDataObject* data = new TextDataObject(text);
  IDropSource* source = new TextDropSource();
  DWORD effect = DROPEFFECT_NONE;
  in_drag_ = true;
  UpdateAlphaTarget();
  ::ReleaseCapture();
  ::DoDragDrop(data, source, DROPEFFECT_COPY, &effect);
  in_drag_ = false;
  data->Release();
  source->Release();
  down_id_ = 0;
  down_part_ = Part::kNone;
  hover_id_ = 0;
  hover_part_ = Part::kNone;
  UpdateAlphaTarget();
  ::InvalidateRect(shelf_, nullptr, FALSE);
}

LRESULT CopyShelf::OnShelf(UINT msg, WPARAM wp, LPARAM lp) {
  switch (msg) {
    case WM_MOUSEACTIVATE:
      return MA_NOACTIVATE;
    case WM_ERASEBKGND:
      return 1;
    case WM_PAINT: {
      PAINTSTRUCT ps;
      HDC dc = ::BeginPaint(shelf_, &ps);
      Paint(dc);
      ::EndPaint(shelf_, &ps);
      return 0;
    }
    case WM_SETCURSOR: {
      POINT pt;
      ::GetCursorPos(&pt);
      ::ScreenToClient(shelf_, &pt);
      if (HitTest(pt).part != Part::kNone) {
        ::SetCursor(::LoadCursorW(nullptr, IDC_HAND));
        return TRUE;
      }
      break;
    }
    case WM_MOUSEMOVE: {
      const POINT pt = {static_cast<short>(LOWORD(lp)),
                        static_cast<short>(HIWORD(lp))};
      if (!tracking_leave_) {
        TRACKMOUSEEVENT tme = {sizeof(tme), TME_LEAVE, shelf_, 0};
        tracking_leave_ = ::TrackMouseEvent(&tme) != FALSE;
      }
      const Hit hit = HitTest(pt);
      const uint64_t id =
          hit.index < model_.cards().size() ? model_.cards()[hit.index].id : 0;
      if (id != hover_id_ || hit.part != hover_part_) {
        hover_id_ = id;
        hover_part_ = hit.part;
        UpdateAlphaTarget();
        ::InvalidateRect(shelf_, nullptr, FALSE);
      }
      if ((wp & MK_LBUTTON) && down_part_ == Part::kBody && down_id_ != 0 &&
          !in_drag_) {
        const int dx = std::abs(pt.x - down_pt_.x);
        const int dy = std::abs(pt.y - down_pt_.y);
        if (dx > ::GetSystemMetrics(SM_CXDRAG) ||
            dy > ::GetSystemMetrics(SM_CYDRAG)) {
          for (size_t i = 0; i < model_.cards().size(); ++i) {
            if (model_.cards()[i].id == down_id_) {
              StartDrag(i);
              break;
            }
          }
        }
      }
      return 0;
    }
    case WM_MOUSELEAVE:
      tracking_leave_ = false;
      hover_id_ = 0;
      hover_part_ = Part::kNone;
      UpdateAlphaTarget();
      ::InvalidateRect(shelf_, nullptr, FALSE);
      return 0;
    case WM_LBUTTONDOWN: {
      const POINT pt = {static_cast<short>(LOWORD(lp)),
                        static_cast<short>(HIWORD(lp))};
      const Hit hit = HitTest(pt);
      if (hit.part == Part::kNone) return 0;
      down_id_ = model_.cards()[hit.index].id;
      down_part_ = hit.part;
      down_pt_ = pt;
      ::SetCapture(shelf_);
      return 0;
    }
    case WM_LBUTTONUP: {
      if (::GetCapture() == shelf_) ::ReleaseCapture();
      const POINT pt = {static_cast<short>(LOWORD(lp)),
                        static_cast<short>(HIWORD(lp))};
      const Hit hit = HitTest(pt);
      const uint64_t id = down_id_;
      const Part part = down_part_;
      down_id_ = 0;
      down_part_ = Part::kNone;
      if (id == 0 || hit.part != part || hit.index >= model_.cards().size() ||
          model_.cards()[hit.index].id != id) {
        return 0;
      }
      const ShelfCard card = model_.cards()[hit.index];
      if (part == Part::kClose) {
        model_.Remove(id);
        hover_id_ = 0;
        hover_part_ = Part::kNone;
        Relayout();
      } else if (part == Part::kPin) {
        model_.SetPinned(id, !card.pinned, ::GetTickCount64());
        ::InvalidateRect(shelf_, nullptr, FALSE);
      } else if (part == Part::kBody) {
        CopyToClipboard(card.text);
        flash_id_ = id;
        ::SetTimer(host_, kTimerFlash, 1200, nullptr);
        ::InvalidateRect(shelf_, nullptr, FALSE);
      }
      return 0;
    }
    case WM_DISPLAYCHANGE:
    case WM_SETTINGCHANGE:
    case WM_DPICHANGED:
      Relayout();
      return 0;
    default:
      break;
  }
  return ::DefWindowProcW(shelf_, msg, wp, lp);
}

// --- Tray icon and menu ------------------------------------------------------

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
  HBITMAP color = ::CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
  ::ReleaseDC(nullptr, dc);
  if (color == nullptr || bits == nullptr) return nullptr;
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
      // Blue rounded square.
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
        // White text cursor and faded bar.
        if (fx >= 16 * k && fx <= 22 * k && fy >= 16 * k && fy <= 48 * k) {
          v = pbgra(255, 255, 255, 255);
        } else if (fx >= 27 * k && fx <= 49 * k && fy >= 27 * k &&
                   fy <= 37 * k) {
          v = pbgra(0xAB, 0xBD, 0xF5, 255);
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
  ::DeleteObject(mask);
  return icon;
}

void CopyShelf::AddTrayIcon() {
  NOTIFYICONDATAW nid = {};
  nid.cbSize = sizeof(nid);
  nid.hWnd = host_;
  nid.uID = kTrayId;
  nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
  nid.uCallbackMessage = kTrayMessage;
  nid.hIcon = MakeTrayIcon();
  if (nid.hIcon == nullptr) nid.hIcon = ::LoadIconW(nullptr, IDI_APPLICATION);
  wcsncpy_s(nid.szTip, L"サキヨミ コピー棚（クリックでメニュー）", _TRUNCATE);
  tray_added_ = ::Shell_NotifyIconW(NIM_ADD, &nid) != FALSE;
  if (nid.hIcon != nullptr) ::DestroyIcon(nid.hIcon);  // the shell keeps a copy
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

void CopyShelf::ShowTrayMenu() {
  RefreshSettings();
  HMENU menu = ::CreatePopupMenu();
  ::AppendMenuW(menu, MF_STRING | (enabled_ ? MF_CHECKED : 0), kCmdToggle,
                L"コピー棚 オン/オフ");
  ::AppendMenuW(menu, MF_STRING | (model_.cards().empty() ? MF_GRAYED : 0),
                kCmdCloseAll, L"カードをすべて閉じる");
  ::AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
  ::AppendMenuW(menu, MF_STRING, kCmdSettings, L"設定を開く…");
  POINT pt;
  ::GetCursorPos(&pt);
  // Needed so that the menu closes when the user clicks elsewhere.
  ::SetForegroundWindow(host_);
  const UINT cmd = ::TrackPopupMenu(
      menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON | TPM_BOTTOMALIGN |
                TPM_RIGHTALIGN,
      pt.x, pt.y, 0, host_, nullptr);
  ::PostMessageW(host_, WM_NULL, 0, 0);
  ::DestroyMenu(menu);
  switch (cmd) {
    case kCmdToggle:
      SaveEnabled(!enabled_);
      RefreshSettings();
      SetEnabled(enabled_);
      break;
    case kCmdCloseAll:
      model_.Clear();
      Relayout();
      break;
    case kCmdSettings:
      Process::SpawnMozcProcess("mozc_tool",
                                "--mode=config_dialog --config_tab=run_with_you");
      break;
    default:
      break;
  }
}

LRESULT CopyShelf::OnHost(UINT msg, WPARAM wp, LPARAM lp) {
  if (msg == taskbar_created_msg_ && taskbar_created_msg_ != 0) {
    tray_added_ = false;
    AddTrayIcon();
    return 0;
  }
  switch (msg) {
    case WM_CLIPBOARDUPDATE:
      OnClipboardUpdate();
      return 0;
    case WM_TIMER:
      if (wp == kTimerRetry) {
        OnClipboardUpdate();
      } else if (wp == kTimerTick) {
        OnTick();
      } else if (wp == kTimerFade) {
        if (alpha_ < alpha_target_) {
          alpha_ = std::min(alpha_target_, alpha_ + kFadeStep);
        } else {
          alpha_ = std::max(alpha_target_, alpha_ - kFadeStep);
        }
        ApplyAlpha();
        if (alpha_ == alpha_target_) ::KillTimer(host_, kTimerFade);
      } else if (wp == kTimerFlash) {
        ::KillTimer(host_, kTimerFlash);
        flash_id_ = 0;
        if (shelf_ != nullptr) ::InvalidateRect(shelf_, nullptr, FALSE);
      }
      return 0;
    case kTrayMessage:
      if (LOWORD(lp) == WM_LBUTTONUP || LOWORD(lp) == WM_RBUTTONUP ||
          LOWORD(lp) == WM_CONTEXTMENU) {
        ShowTrayMenu();
      }
      return 0;
    default:
      break;
  }
  return ::DefWindowProcW(host_, msg, wp, lp);
}

}  // namespace

bool StartCopyShelf() {
  if (g_shelf != nullptr) return false;
  // Drag and drop needs OLE (the caller has initialized COM as STA).
  ::OleInitialize(nullptr);
  g_shelf = new CopyShelf();
  if (!g_shelf->Create()) {
    g_shelf->Destroy();
    delete g_shelf;
    g_shelf = nullptr;
    return false;
  }
  return true;
}

void StopCopyShelf() {
  if (g_shelf == nullptr) return;
  g_shelf->Destroy();
  delete g_shelf;
  g_shelf = nullptr;
}

}  // namespace win32
}  // namespace renderer
}  // namespace mozc
