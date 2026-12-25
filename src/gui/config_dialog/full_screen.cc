// Copyright 2026 sakiyomi contributors (BSD-3-Clause, same terms as Mozc).

#include "gui/config_dialog/full_screen.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif  // NOMINMAX
#include <windows.h>
#include <shellapi.h>
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "user32.lib")
#endif  // _WIN32

namespace mozc {
namespace gui {
namespace {

#ifdef _WIN32
// The window in front covers its whole screen, the taskbar included.
bool FrontWindowCoversItsScreen() {
  const HWND front = ::GetForegroundWindow();
  if (front == nullptr || front == ::GetShellWindow()) return false;
  wchar_t name[32] = {};
  ::GetClassNameW(front, name, 32);
  // The desktop itself, after a click on it.
  if (::lstrcmpiW(name, L"WorkerW") == 0 || ::lstrcmpiW(name, L"Progman") == 0) {
    return false;
  }
  // A maximized window is as large when the taskbar hides itself, but it has
  // a title bar.
  if (::IsZoomed(front) &&
      (::GetWindowLongW(front, GWL_STYLE) & WS_CAPTION) == WS_CAPTION) {
    return false;
  }
  RECT window = {};
  MONITORINFO monitor = {sizeof(monitor)};
  if (!::GetWindowRect(front, &window) ||
      !::GetMonitorInfoW(::MonitorFromWindow(front, MONITOR_DEFAULTTONEAREST),
                         &monitor)) {
    return false;
  }
  const RECT& screen = monitor.rcMonitor;
  return window.left <= screen.left && window.top <= screen.top &&
         window.right >= screen.right && window.bottom >= screen.bottom;
}
#endif  // _WIN32

}  // namespace

bool SakiyomiFullScreenAppActive() {
#ifdef _WIN32
  QUERY_USER_NOTIFICATION_STATE state = QUNS_ACCEPTS_NOTIFICATIONS;
  if (SUCCEEDED(::SHQueryUserNotificationState(&state)) &&
      (state == QUNS_RUNNING_D3D_FULL_SCREEN ||
       state == QUNS_PRESENTATION_MODE)) {
    return true;
  }
  // The other answers are not relied on. QUNS_BUSY is also given when this
  // process may not look into the shell (it runs elevated, or was restarted),
  // and a window that believed it would wait for ever; and during the first
  // hour of a new account (QUNS_QUIET_TIME) nothing is said about full screen.
  return FrontWindowCoversItsScreen();
#else   // _WIN32
  return false;
#endif  // _WIN32
}

}  // namespace gui
}  // namespace mozc
