// Copyright 2026 sakiyomi contributors (BSD-3-Clause, same terms as Mozc).

#include "session/first_run_welcome.h"

#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <utility>

#include "base/file_util.h"
#include "base/process.h"
#include "base/system_util.h"

namespace mozc {
namespace session {
namespace {

std::atomic<bool> g_checked{false};
std::mutex g_mu;
std::function<void()> g_launcher = [] {
#ifdef _WIN32
  Process::SpawnMozcProcess("mozc_tool", "--mode=welcome");
#endif  // _WIN32
};

}  // namespace

// static
std::string FirstRunWelcome::MarkerPath() {
  return FileUtil::JoinPath(SystemUtil::GetUserProfileDirectory(),
                            "welcome_shown.txt");
}

// static
void FirstRunWelcome::MaybeShow() {
  if (g_checked.load(std::memory_order_relaxed)) return;
  std::function<void()> launcher;
  {
    std::lock_guard<std::mutex> lock(g_mu);
    if (g_checked.load()) return;
    g_checked.store(true);
    if (FileUtil::FileExists(MarkerPath()).ok()) return;
    // Mark first: the tour is offered once, even if it is closed at once.
    if (!FileUtil::SetContents(MarkerPath(), "shown\n").ok()) return;
    launcher = g_launcher;
  }
  if (launcher) launcher();
}

// static
void FirstRunWelcome::SetLauncherForTesting(std::function<void()> launcher) {
  std::lock_guard<std::mutex> lock(g_mu);
  g_launcher = std::move(launcher);
}

// static
void FirstRunWelcome::ResetForTest() {
  std::lock_guard<std::mutex> lock(g_mu);
  g_checked.store(false);
}

}  // namespace session
}  // namespace mozc
