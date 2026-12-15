// Copyright 2026 sakiyomi contributors (BSD-3-Clause, same terms as Mozc).

#include "session/first_run_welcome.h"

#include "base/file_util.h"
#include "testing/gunit.h"
#include "testing/mozctest.h"

namespace mozc {
namespace session {
namespace {

class FirstRunWelcomeTest : public testing::TestWithTempUserProfile {};

TEST_F(FirstRunWelcomeTest, ShownOnceThenRemembered) {
  int shown = 0;
  FirstRunWelcome::SetLauncherForTesting([&shown] { ++shown; });
  FirstRunWelcome::ResetForTest();
  FirstRunWelcome::MaybeShow();
  FirstRunWelcome::MaybeShow();
  EXPECT_EQ(shown, 1);
  EXPECT_TRUE(FileUtil::FileExists(FirstRunWelcome::MarkerPath()).ok());

  // A later server process (marker exists): not shown again.
  FirstRunWelcome::ResetForTest();
  FirstRunWelcome::MaybeShow();
  EXPECT_EQ(shown, 1);
  FirstRunWelcome::SetLauncherForTesting(nullptr);
}

}  // namespace
}  // namespace session
}  // namespace mozc
