// sakiyomi copy shelf (コピー棚): how other sakiyomi programs find, start,
// open and close the shelf. The shelf itself runs in
// "mozc_broker.exe --mode=copy_shelf" (one per Windows session, started at
// logon by the prelauncher, or by the TIP / settings when it is missing).
//
// Used by the TIP (language bar item, start on activation), the settings
// dialog (read the settings again after saving), the prelauncher and the
// installer / updater (ask it to close before files are replaced).

#ifndef MOZC_WIN32_COPY_SHELF_COPY_SHELF_IPC_H_
#define MOZC_WIN32_COPY_SHELF_COPY_SHELF_IPC_H_

#include <windows.h>

namespace mozc {
namespace win32 {
namespace copy_shelf {

// The hidden top-level window of the shelf process (tray icon, timers,
// clipboard listener). FindWindow finds it; WM_CLOSE posted to it ends the
// process.
inline constexpr wchar_t kHostWindowClass[] = L"SakiyomiCopyShelfHost";
// Registered window messages (RegisterWindowMessage) posted to the host.
inline constexpr wchar_t kShowMessageName[] = L"SakiyomiCopyShelf.Show";
inline constexpr wchar_t kReloadMessageName[] = L"SakiyomiCopyShelf.Reload";
// One shelf per session.
inline constexpr wchar_t kMutexName[] = L"Local\\SakiyomiCopyShelf";
// mozc_broker.exe --mode=...
inline constexpr char kModeRun[] = "copy_shelf";
inline constexpr char kModeShow[] = "copy_shelf_show";

// The host window of the running shelf, or nullptr.
HWND FindShelfHost();
inline bool IsShelfRunning() { return FindShelfHost() != nullptr; }

// True when this process may start the shelf: an ordinary (medium integrity)
// process of a user session, not a sandbox (AppContainer, low integrity) and
// not elevated (an elevated shelf could not take drops from normal apps).
bool ProcessMayStartShelf();

// Starts "mozc_broker.exe --mode=copy_shelf" (or copy_shelf_show) from the
// installation folder. A second shelf exits by itself (named mutex).
bool StartShelfProcess(bool show);

// The language bar item "コピー棚": opens the running shelf, or starts it
// opened. Returns false if nothing could be done.
bool OpenShelf();

// After the settings were saved: the running shelf reads them again; when no
// shelf runs and |enabled| is true, one is started.
void NotifySettingsChanged(bool enabled);

// From the TIP activation: starts the shelf when it is not running and
// |enabled| is true. Tries at most once a minute per process, and only where
// ProcessMayStartShelf() is true.
void EnsureShelfRunning(bool enabled);

// Asks the running shelf to close (installer / updater). Returns true if a
// shelf was found.
bool CloseShelf();

}  // namespace copy_shelf
}  // namespace win32
}  // namespace mozc

#endif  // MOZC_WIN32_COPY_SHELF_COPY_SHELF_IPC_H_
