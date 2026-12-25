// Copyright 2026 sakiyomi contributors (BSD-3-Clause, same terms as Mozc).

// The windows of mio that open by themselves are opened by the application
// that sent the key, once, and only by one that may open windows.

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "base/file_util.h"
#include "config/config_handler.h"
#include "engine/mock_data_engine_factory.h"
#include "protocol/commands.pb.h"
#include "protocol/config.pb.h"
#include "session/first_run_welcome.h"
#include "session/monthly_recap.h"
#include "session/session_handler.h"
#include "session/session_handler_test_util.h"
#include "session/typing_history.h"
#include "testing/gunit.h"

namespace mozc {
namespace {

using ::mozc::session::FirstRunWelcome;
using ::mozc::session::MonthlyRecap;
using ::mozc::session::TypingHistory;
using ::mozc::session::TypingHistoryEntry;
using ::mozc::session::TypingHistoryLog;

class SessionHandlerWindowTest
    : public session::testing::SessionHandlerTestBase {
 protected:
  void SetUp() override {
    SessionHandlerTestBase::SetUp();
    FileUtil::UnlinkIfExists(FirstRunWelcome::MarkerPath()).IgnoreError();
    FirstRunWelcome::ResetForTest();
    MonthlyRecap::ResetForTest();
    MonthlyRecap::DeleteFiles();
    config::Config config = config::ConfigHandler::GetCopiedConfig();
    config.set_run_with_you_monthly_recap(true);
    config::ConfigHandler::SetConfig(config);
    handler_ = std::make_unique<SessionHandler>(
        MockDataEngineFactory::Create().value());
    commands::Command command;
    command.mutable_input()->set_type(commands::Input::CREATE_SESSION);
    ASSERT_TRUE(handler_->EvalCommand(&command));
    id_ = command.output().id();
  }

  void TearDown() override {
    handler_.reset();
    MonthlyRecap::ResetForTest();
    MonthlyRecap::DeleteFiles();
    SessionHandlerTestBase::TearDown();
  }

  commands::Output::ToolMode TypeA(bool can_open_windows) {
    commands::Command command;
    commands::Input* input = command.mutable_input();
    input->set_id(id_);
    input->set_type(commands::Input::SEND_KEY);
    input->mutable_key()->set_key_code('a');
    input->mutable_context()->set_can_open_windows(can_open_windows);
    EXPECT_TRUE(handler_->EvalCommand(&command));
    return command.output().launch_tool_mode();
  }

  std::unique_ptr<SessionHandler> handler_;
  uint64_t id_ = 0;
};

TEST_F(SessionHandlerWindowTest, TheTourAfterInstalling) {
  EXPECT_EQ(TypeA(false), commands::Output::NO_TOOL);
  EXPECT_EQ(TypeA(true), commands::Output::WELCOME_FIRST_RUN);
  EXPECT_EQ(TypeA(true), commands::Output::NO_TOOL);
}

TEST_F(SessionHandlerWindowTest, TheRecapOfAFinishedMonth) {
  EXPECT_TRUE(FirstRunWelcome::MarkShown());
  std::string month = "2026-11";
  MonthlyRecap::SetMonthForTesting([&month] { return month; });
  EXPECT_EQ(TypeA(true), commands::Output::NO_TOOL);
  MonthlyRecap::RecordCommit("会議の資料です", "a.exe");
  month = "2026-12";
  MonthlyRecap::CheckMonthEnd();
  EXPECT_EQ(TypeA(false), commands::Output::NO_TOOL);
  EXPECT_EQ(TypeA(true), commands::Output::MONTHLY_RECAP_TOAST);
  EXPECT_EQ(TypeA(true), commands::Output::NO_TOOL);
}

// モジレコ is opened and a line deleted before anything has been typed since the
// server started.
TEST_F(SessionHandlerWindowTest, DeleteALineRightAfterTheStart) {
  config::Config config = config::ConfigHandler::GetCopiedConfig();
  config.set_run_with_you_typing_history(true);
  config.set_run_with_you_typing_history_minutes(60);
  config::ConfigHandler::SetConfig(config);
  handler_ = std::make_unique<SessionHandler>(
      MockDataEngineFactory::Create().value());
  TypingHistory::ResetForTest();
  TypingHistory::Apply(true, 60);
  TypingHistory::RecordTyped("消す行", "a.exe", false);
  TypingHistory::RecordTyped("残す行", "b.exe", false);
  TypingHistory::FlushForTest();
  std::string stored;
  ASSERT_TRUE(TypingHistory::ReadStored(&stored));
  const std::vector<TypingHistoryEntry> lines = TypingHistoryLog::Parse(stored);
  ASSERT_EQ(lines.size(), 2);

  TypingHistory::ResetForTest();
  commands::Command command;
  command.mutable_input()->set_type(commands::Input::SEND_COMMAND);
  commands::SessionCommand* session_command =
      command.mutable_input()->mutable_command();
  session_command->set_type(commands::SessionCommand::RECORD_TYPING_HISTORY);
  session_command->set_typing_history_delete_start_ms(lines[0].start_ms);
  handler_->EvalCommand(&command);
  TypingHistory::FlushForTest();
  ASSERT_TRUE(TypingHistory::ReadStored(&stored));
  EXPECT_EQ(stored.find("消す行"), std::string::npos);
  EXPECT_NE(stored.find("残す行"), std::string::npos);
  TypingHistory::Clear();
  TypingHistory::FlushForTest();
  TypingHistory::ResetForTest();
}

}  // namespace
}  // namespace mozc
