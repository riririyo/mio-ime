// Copyright 2026 sakiyomi contributors (BSD-3-Clause, same terms as Mozc).

#include "session/first_run_welcome.h"

#include <atomic>
#include <string>

#include "base/file_util.h"
#include "base/system_util.h"

namespace mozc {
namespace session {
namespace {

std::atomic<bool> g_checked{false};

}  // namespace

// static
std::string FirstRunWelcome::MarkerPath() {
  return FileUtil::JoinPath(SystemUtil::GetUserProfileDirectory(),
                            "welcome_shown.txt");
}

// static
bool FirstRunWelcome::TakeRequest() {
  if (g_checked.exchange(true, std::memory_order_relaxed)) return false;
  return !FileUtil::FileExists(MarkerPath()).ok();
}

// static
bool FirstRunWelcome::MarkShown() {
  return FileUtil::SetContents(MarkerPath(), "shown\n").ok();
}

// static
void FirstRunWelcome::ResetForTest() { g_checked.store(false); }

}  // namespace session
}  // namespace mozc
