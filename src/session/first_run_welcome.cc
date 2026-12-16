// Copyright 2026 sakiyomi contributors (BSD-3-Clause, same terms as Mozc).

#include "session/first_run_welcome.h"

#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <utility>

#include "base/const.h"
#include "base/file_util.h"
#include "base/process.h"
#include "base/system_util.h"

namespace mozc {
namespace session {
namespace {

std::atomic<bool> g_checked{false};
std::mutex g_mu;
// Tries left in this server process when starting the tour failed.
int g_tries_left = 3;
std::function<bool()> g_launcher = []() -> bool {
#ifdef _WIN32
  // kMozcTool is "mozc_tool.exe": CreateProcess needs the full file name.
  return Process::SpawnMozcProcess(kMozcTool, "--mode=welcome_first_run");
#else   // _WIN32
  return false;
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
  std::function<bool()> launcher;
  {
    std::lock_guard<std::mutex> lock(g_mu);
    if (g_checked.load()) return;
    if (FileUtil::FileExists(MarkerPath()).ok()) {
      g_checked.store(true);
      return;
    }
    launcher = g_launcher;
    // Only one start at a time; a failed start may be tried again below.
    g_checked.store(true);
  }
  // The marker is not written here: the tour window writes it when it is
  // really on the screen (MarkShown), so a tour that could not start is
  // offered again by a later server process.
  const bool started = launcher && launcher();
  if (!started) {
    std::lock_guard<std::mutex> lock(g_mu);
    if (--g_tries_left > 0) g_checked.store(false);
  }
}

// static
bool FirstRunWelcome::MarkShown() {
  return FileUtil::SetContents(MarkerPath(), "shown\n").ok();
}

// static
void FirstRunWelcome::SetLauncherForTesting(std::function<bool()> launcher) {
  std::lock_guard<std::mutex> lock(g_mu);
  g_launcher = std::move(launcher);
}

// static
void FirstRunWelcome::ResetForTest() {
  std::lock_guard<std::mutex> lock(g_mu);
  g_checked.store(false);
  g_tries_left = 3;
}

}  // namespace session
}  // namespace mozc
