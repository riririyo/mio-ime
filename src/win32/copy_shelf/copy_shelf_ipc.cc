#include "win32/copy_shelf/copy_shelf_ipc.h"

#include <windows.h>

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>

#include "base/const.h"
#include "base/process.h"

namespace mozc {
namespace win32 {
namespace copy_shelf {
namespace {

constexpr uint64_t kRetryIntervalMs = 60 * 1000;

UINT ShowMessage() { return ::RegisterWindowMessageW(kShowMessageName); }
UINT ReloadMessage() { return ::RegisterWindowMessageW(kReloadMessageName); }

}  // namespace

HWND FindShelfHost() { return ::FindWindowW(kHostWindowClass, nullptr); }

bool ProcessMayStartShelf() {
  DWORD session = 0;
  if (!::ProcessIdToSessionId(::GetCurrentProcessId(), &session) ||
      session == 0) {
    return false;
  }
  HANDLE token = nullptr;
  if (!::OpenProcessToken(::GetCurrentProcess(), TOKEN_QUERY, &token)) {
    return false;
  }
  bool ok = true;
  DWORD is_app_container = 0;
  DWORD size = 0;
  if (::GetTokenInformation(token, TokenIsAppContainer, &is_app_container,
                            sizeof(is_app_container), &size) &&
      is_app_container != 0) {
    ok = false;
  }
  if (ok) {
    size = 0;
    ::GetTokenInformation(token, TokenIntegrityLevel, nullptr, 0, &size);
    if (size == 0) {
      ok = false;
    } else {
      std::unique_ptr<BYTE[]> buffer(new BYTE[size]);
      if (!::GetTokenInformation(token, TokenIntegrityLevel, buffer.get(),
                                 size, &size)) {
        ok = false;
      } else {
        const auto* label =
            reinterpret_cast<const TOKEN_MANDATORY_LABEL*>(buffer.get());
        const PSID sid = label->Label.Sid;
        const UCHAR count = *::GetSidSubAuthorityCount(sid);
        const DWORD rid =
            count == 0 ? 0 : *::GetSidSubAuthority(sid, count - 1);
        ok = rid >= SECURITY_MANDATORY_MEDIUM_RID &&
             rid < SECURITY_MANDATORY_HIGH_RID;
      }
    }
  }
  ::CloseHandle(token);
  return ok;
}

bool StartShelfProcess(bool show) {
  const std::string arg =
      std::string("--mode=") + (show ? kModeShow : kModeRun);
  return Process::SpawnMozcProcess(kMozcBroker, arg);
}

bool OpenShelf() {
  if (HWND host = FindShelfHost(); host != nullptr) {
    return ::PostMessageW(host, ShowMessage(), 0, 0) != FALSE;
  }
  if (!ProcessMayStartShelf()) return false;
  return StartShelfProcess(/*show=*/true);
}

void NotifySettingsChanged(bool enabled) {
  if (HWND host = FindShelfHost(); host != nullptr) {
    ::PostMessageW(host, ReloadMessage(), 0, 0);
    return;
  }
  if (enabled && ProcessMayStartShelf()) StartShelfProcess(/*show=*/false);
}

void EnsureShelfRunning(bool enabled) {
  if (!enabled || IsShelfRunning()) return;
  static std::atomic<uint64_t> last_try_ms{0};
  const uint64_t now = ::GetTickCount64();
  const uint64_t last = last_try_ms.load();
  if (last != 0 && now - last < kRetryIntervalMs) return;
  last_try_ms.store(now);
  if (!ProcessMayStartShelf()) return;
  StartShelfProcess(/*show=*/false);
}

bool CloseShelf() {
  HWND host = FindShelfHost();
  if (host == nullptr) return false;
  ::PostMessageW(host, WM_CLOSE, 0, 0);
  return true;
}

}  // namespace copy_shelf
}  // namespace win32
}  // namespace mozc
