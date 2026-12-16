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
  FirstRunWelcome::SetLauncherForTesting([&shown] {
    ++shown;
    return true;
  });
  FirstRunWelcome::ResetForTest();
  FirstRunWelcome::MaybeShow();
  FirstRunWelcome::MaybeShow();
  EXPECT_EQ(shown, 1);
  // The server does not write the marker: the tour window does when it is
  // on the screen.
  EXPECT_FALSE(FileUtil::FileExists(FirstRunWelcome::MarkerPath()).ok());
  EXPECT_TRUE(FirstRunWelcome::MarkShown());
  EXPECT_TRUE(FileUtil::FileExists(FirstRunWelcome::MarkerPath()).ok());

  // A later server process (marker exists): not shown again.
  FirstRunWelcome::ResetForTest();
  FirstRunWelcome::MaybeShow();
  EXPECT_EQ(shown, 1);
  FirstRunWelcome::SetLauncherForTesting(nullptr);
}

// A tour that could not be started is tried again (a few times), and a
// later server process offers it again because no marker was written.
TEST_F(FirstRunWelcomeTest, FailedStartIsTriedAgain) {
  int tries = 0;
  FirstRunWelcome::SetLauncherForTesting([&tries] {
    ++tries;
    return false;
  });
  FirstRunWelcome::ResetForTest();
  for (int i = 0; i < 10; ++i) FirstRunWelcome::MaybeShow();
  EXPECT_EQ(tries, 3);
  EXPECT_FALSE(FileUtil::FileExists(FirstRunWelcome::MarkerPath()).ok());

  int shown = 0;
  FirstRunWelcome::SetLauncherForTesting([&shown] {
    ++shown;
    return true;
  });
  FirstRunWelcome::ResetForTest();  // a later server process
  FirstRunWelcome::MaybeShow();
  EXPECT_EQ(shown, 1);
  FirstRunWelcome::SetLauncherForTesting(nullptr);
}

}  // namespace
}  // namespace session
}  // namespace mozc
