// Copyright 2026 sakiyomi contributors (BSD-3-Clause, same terms as Mozc).

#include "session/first_run_welcome.h"

#include "base/file_util.h"
#include "testing/gunit.h"
#include "testing/mozctest.h"

namespace mozc {
namespace session {
namespace {

class FirstRunWelcomeTest : public testing::TestWithTempUserProfile {};

TEST_F(FirstRunWelcomeTest, AskedForOnceThenRemembered) {
  FirstRunWelcome::ResetForTest();
  EXPECT_TRUE(FirstRunWelcome::TakeRequest());
  EXPECT_FALSE(FirstRunWelcome::TakeRequest());
  // The server does not write the marker: the tour window does when it is
  // on the screen. Until then a later server process asks again.
  EXPECT_FALSE(FileUtil::FileExists(FirstRunWelcome::MarkerPath()).ok());
  FirstRunWelcome::ResetForTest();
  EXPECT_TRUE(FirstRunWelcome::TakeRequest());

  EXPECT_TRUE(FirstRunWelcome::MarkShown());
  EXPECT_TRUE(FileUtil::FileExists(FirstRunWelcome::MarkerPath()).ok());
  FirstRunWelcome::ResetForTest();
  EXPECT_FALSE(FirstRunWelcome::TakeRequest());
}

}  // namespace
}  // namespace session
}  // namespace mozc
