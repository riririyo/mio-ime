// Copyright 2026 sakiyomi contributors (BSD-3-Clause, same terms as Mozc).

#include "session/typing_history.h"
#include "session/typing_history_crypto.h"

#include <string>
#include <vector>

#include "absl/time/clock.h"
#include "absl/time/time.h"
#include "base/file_util.h"
#include "prediction/recent_typed_text.h"
#include "testing/gunit.h"
#include "testing/mozctest.h"

namespace mozc {
namespace session {
namespace {

constexpr int64_t kT0 = 1765500000000;  // some time in December 2025, in ms

TEST(TypingHistoryLogTest, MergesTypedPiecesOfTheSameApp) {
  TypingHistoryLog log;
  EXPECT_TRUE(log.Add(false, "今日は", "notepad.exe", kT0));
  EXPECT_TRUE(log.Add(false, "会議です", "notepad.exe", kT0 + 2000));
  ASSERT_EQ(log.entries().size(), 1);
  EXPECT_EQ(log.entries()[0].text, "今日は会議です");
  EXPECT_EQ(log.entries()[0].start_ms, kT0);
  EXPECT_EQ(log.entries()[0].last_ms, kT0 + 2000);

  // Another application, a deletion, or a long pause starts a new entry.
  log.Add(false, "了解", "slack.exe", kT0 + 3000);
  log.Add(true, "解", "slack.exe", kT0 + 3500, /*backward=*/true);
  log.Add(false, "あとで", "slack.exe",
          kT0 + 3500 + TypingHistoryLog::kMergeGapMs + 1);
  ASSERT_EQ(log.entries().size(), 4);
  EXPECT_EQ(log.entries()[1].text, "了解");
  EXPECT_TRUE(log.entries()[2].deleted);
  EXPECT_EQ(log.entries()[3].text, "あとで");
}

TEST(TypingHistoryLogTest, BackspaceDeletionsReadInTextOrder) {
  TypingHistoryLog log;
  // Backspace over "会議" deletes "議" first, then "会".
  log.Add(true, "議", "", kT0, /*backward=*/true);
  log.Add(true, "会", "", kT0 + 100, /*backward=*/true);
  ASSERT_EQ(log.entries().size(), 1);
  EXPECT_EQ(log.entries()[0].text, "会議");
  // Delete (forward) appends.
  TypingHistoryLog forward;
  forward.Add(true, "会", "", kT0, /*backward=*/false);
  forward.Add(true, "議", "", kT0 + 100, /*backward=*/false);
  EXPECT_EQ(forward.entries()[0].text, "会議");
}

TEST(TypingHistoryLogTest, IgnoresEmptyText) {
  TypingHistoryLog log;
  EXPECT_FALSE(log.Add(false, "", "a.exe", kT0));
  EXPECT_TRUE(log.empty());
}

TEST(TypingHistoryLogTest, PrunesOldEntriesLikeADashcam) {
  TypingHistoryLog log;
  log.SetRetentionMinutes(30);
  log.Add(false, "古い", "a.exe", kT0);
  log.Add(false, "新しい", "b.exe", kT0 + 20 * 60 * 1000);
  EXPECT_FALSE(log.Prune(kT0 + 29 * 60 * 1000));
  EXPECT_EQ(log.entries().size(), 2);
  EXPECT_TRUE(log.Prune(kT0 + 31 * 60 * 1000));
  ASSERT_EQ(log.entries().size(), 1);
  EXPECT_EQ(log.entries()[0].text, "新しい");
}

TEST(TypingHistoryLogTest, RetentionIsClamped) {
  TypingHistoryLog log;
  EXPECT_EQ(log.retention_minutes(), TypingHistoryLog::kDefaultRetentionMinutes);
  log.SetRetentionMinutes(0);
  EXPECT_EQ(log.retention_minutes(), TypingHistoryLog::kMinRetentionMinutes);
  log.SetRetentionMinutes(100000);
  EXPECT_EQ(log.retention_minutes(), TypingHistoryLog::kMaxRetentionMinutes);
}

TEST(TypingHistoryLogTest, KeepsUpToThirtyDays) {
  constexpr int64_t kDayMs = 24LL * 60 * 60 * 1000;
  TypingHistoryLog log;
  log.SetRetentionMinutes(43200);
  EXPECT_EQ(log.retention_minutes(), 43200);
  log.Add(false, "ひと月まえ", "a.exe", kT0);
  log.Add(false, "きょう", "a.exe", kT0 + 29 * kDayMs);
  EXPECT_FALSE(log.Prune(kT0 + 29 * kDayMs + 1000));
  EXPECT_EQ(log.entries().size(), 2);
  EXPECT_TRUE(log.Prune(kT0 + 31 * kDayMs));
  ASSERT_EQ(log.entries().size(), 1);
  EXPECT_EQ(log.entries()[0].text, "きょう");
}

TEST(TypingHistoryLogTest, SerializeAndParseRoundTrip) {
  TypingHistoryLog log;
  log.Add(false, "タブ\tと\n改行と\\", "my app.exe", kT0);
  log.Add(true, "消した", "my app.exe", kT0 + 10);
  const std::string data = log.Serialize();
  const std::vector<TypingHistoryEntry> parsed = TypingHistoryLog::Parse(data);
  ASSERT_EQ(parsed.size(), 2);
  EXPECT_EQ(parsed[0], log.entries()[0]);
  EXPECT_EQ(parsed[1], log.entries()[1]);
  // One entry per line: the escaped newline did not split it.
  EXPECT_EQ(parsed[0].text, "タブ\tと\n改行と\\");
}

TEST(TypingHistoryLogTest, ParseSkipsBrokenLines) {
  const std::vector<TypingHistoryEntry> parsed = TypingHistoryLog::Parse(
      "# comment\n"
      "garbage\n"
      "1\t2\tx\tapp\ttext\n"           // bad kind
      "5\t4\tt\tapp\ttext\n"           // last before start
      "1000\t1000\tt\tapp\t\n"         // empty text
      "1000\t2000\td\tapp\tok\r\n");   // good (CRLF)
  ASSERT_EQ(parsed.size(), 1);
  EXPECT_TRUE(parsed[0].deleted);
  EXPECT_EQ(parsed[0].text, "ok");
}

TEST(TypingHistoryLogTest, LoadPrunesAndSorts) {
  TypingHistoryLog writer;
  writer.Add(false, "一", "a.exe", kT0);
  writer.Add(false, "二", "b.exe", kT0 + 61 * 60 * 1000);
  TypingHistoryLog reader;
  reader.SetRetentionMinutes(60);
  reader.Load(writer.Serialize(), kT0 + 62 * 60 * 1000);
  ASSERT_EQ(reader.entries().size(), 1);
  EXPECT_EQ(reader.entries()[0].text, "二");
}

TEST(TypingHistoryLogTest, MaskHidesEveryCharacter) {
  EXPECT_EQ(TypingHistoryLog::Mask("pass"), "＊＊＊＊");
  EXPECT_EQ(TypingHistoryLog::Mask("あい"), "＊＊");
  EXPECT_EQ(TypingHistoryLog::Mask(""), "");
}

TEST(TypingHistoryLogTest, RemovedText) {
  EXPECT_EQ(TypingHistoryLog::RemovedText("かいぎ", "かい"), "ぎ");
  EXPECT_EQ(TypingHistoryLog::RemovedText("かいぎ", "かぎ"), "い");
  EXPECT_EQ(TypingHistoryLog::RemovedText("かいぎ", "いぎ"), "か");
  EXPECT_EQ(TypingHistoryLog::RemovedText("かいぎ", ""), "かいぎ");
  EXPECT_EQ(TypingHistoryLog::RemovedText("かk", "か"), "k");
  EXPECT_EQ(TypingHistoryLog::RemovedText("かか", "か"), "か");
  // Not a removal.
  EXPECT_EQ(TypingHistoryLog::RemovedText("かい", "かいぎ"), "");
  EXPECT_EQ(TypingHistoryLog::RemovedText("かい", "かい"), "");
  EXPECT_EQ(TypingHistoryLog::RemovedText("かいぎ", "かき"), "");
  // Characters that share leading bytes stay whole ("ぎ" E3 81 8E, "き" E3 81
  // 8D).
  EXPECT_EQ(TypingHistoryLog::RemovedText("きぎ", "き"), "ぎ");
  EXPECT_EQ(TypingHistoryLog::RemovedText("ぎき", "き"), "ぎ");
}

class TypingHistoryFileTest : public testing::TestWithTempUserProfile {};

TEST_F(TypingHistoryFileTest, WritesOnlyWhileOnAndDeletesWhenOff) {
  TypingHistory::Apply(false, 60);
  TypingHistory::RecordTyped("ひみつ", "a.exe", false);
  TypingHistory::FlushForTest();
  EXPECT_FALSE(FileUtil::FileExists(TypingHistory::FilePath()).ok());

  TypingHistory::Apply(true, 60);
  EXPECT_TRUE(TypingHistory::IsEnabled());
  TypingHistory::RecordTyped("こんにちは", "a.exe", false);
  TypingHistory::RecordTyped("hunter2", "chrome.exe", /*mask=*/true);
  TypingHistory::RecordDeleted("は", "a.exe", true, false);
  TypingHistory::FlushForTest();
  std::string stored;
  ASSERT_TRUE(TypingHistory::ReadStored(&stored));
  const std::string* contents = &stored;
  const std::vector<TypingHistoryEntry> parsed =
      TypingHistoryLog::Parse(*contents);
  ASSERT_EQ(parsed.size(), 3);
  EXPECT_EQ(parsed[0].text, "こんにちは");
  EXPECT_EQ(parsed[1].text, "＊＊＊＊＊＊＊");
  EXPECT_EQ(parsed[1].app, "chrome.exe");
  EXPECT_TRUE(parsed[2].deleted);
  EXPECT_EQ(contents->find("hunter2"), std::string::npos);
  EXPECT_EQ(contents->find("ひみつ"), std::string::npos);

  TypingHistory::Clear();
  TypingHistory::FlushForTest();
  EXPECT_FALSE(FileUtil::FileExists(TypingHistory::FilePath()).ok());

  TypingHistory::RecordTyped("また", "a.exe", false);
  TypingHistory::FlushForTest();
  EXPECT_TRUE(FileUtil::FileExists(TypingHistory::FilePath()).ok());
  TypingHistory::Apply(false, 60);
  TypingHistory::FlushForTest();
  EXPECT_FALSE(TypingHistory::IsEnabled());
  EXPECT_FALSE(FileUtil::FileExists(TypingHistory::FilePath()).ok());
}

TEST(TypingHistoryLogTest, ExclusionList) {
  EXPECT_TRUE(TypingHistoryLog::IsExcluded("KeePass.exe", "keepass.exe"));
  EXPECT_TRUE(TypingHistoryLog::IsExcluded("keepass.exe", "1password, KeePass"));
  EXPECT_TRUE(TypingHistoryLog::IsExcluded("C:\\Apps\\bank.exe", "bank.exe"));
  EXPECT_TRUE(TypingHistoryLog::IsExcluded("a.exe", "x.exe;\na.exe"));
  EXPECT_FALSE(TypingHistoryLog::IsExcluded("notepad.exe", "keepass.exe"));
  EXPECT_FALSE(TypingHistoryLog::IsExcluded("", "keepass.exe"));
  EXPECT_FALSE(TypingHistoryLog::IsExcluded("keepass.exe", ""));
}

TEST(TypingHistoryLogTest, RemoveOneAndExcluded) {
  TypingHistoryLog log;
  log.Add(false, "a", "keep.exe", kT0);
  log.Add(false, "b", "bank.exe", kT0 + 10000);
  log.Add(false, "c", "keep.exe", kT0 + 20000);
  EXPECT_TRUE(log.RemoveExcluded("bank.exe"));
  ASSERT_EQ(log.entries().size(), 2);
  EXPECT_TRUE(log.RemoveByStart(kT0));
  EXPECT_FALSE(log.RemoveByStart(kT0));
  ASSERT_EQ(log.entries().size(), 1);
  EXPECT_EQ(log.entries()[0].text, "c");
}

TEST(TypingHistoryCryptoTest, RoundTripAndRejectsGarbage) {
  std::string sealed;
  ASSERT_TRUE(SealTypingHistory("ひみつ\tの\n文", &sealed));
  std::string plain;
  ASSERT_TRUE(OpenTypingHistory(sealed, &plain));
  EXPECT_EQ(plain, "ひみつ\tの\n文");
  EXPECT_FALSE(OpenTypingHistory("not a history file", &plain));
  EXPECT_FALSE(OpenTypingHistory("", &plain));
  EXPECT_FALSE(OpenTypingHistory("SKYH9xyz", &plain));
}

TEST_F(TypingHistoryFileTest, ExcludedAppsAreNotRecordedAndOldEntriesGo) {
  TypingHistory::Apply(true, 60);
  TypingHistory::RecordTyped("のこる", "a.exe", false);
  TypingHistory::RecordTyped("きえる", "bank.exe", false);
  TypingHistory::Apply(true, 60, "bank.exe");
  TypingHistory::RecordTyped("きろくしない", "BANK.EXE", false);
  TypingHistory::FlushForTest();
  std::string stored;
  ASSERT_TRUE(TypingHistory::ReadStored(&stored));
  EXPECT_NE(stored.find("のこる"), std::string::npos);
  EXPECT_EQ(stored.find("きえる"), std::string::npos);
  EXPECT_EQ(stored.find("きろくしない"), std::string::npos);
  TypingHistory::Apply(false, 60);
  TypingHistory::FlushForTest();
}

TEST_F(TypingHistoryFileTest, OldPlainFileIsConvertedAndWiped) {
  TypingHistory::Apply(false, 60);  // start from a known state
  TypingHistory::FlushForTest();
  const int64_t now = absl::ToUnixMillis(absl::Now());
  const std::string legacy_text =
      "# old\n" + std::to_string(now - 1000) + "\t" + std::to_string(now - 500) +
      "\tt\ta.exe\tふるい履歴\n";
  ASSERT_TRUE(FileUtil::SetContents(TypingHistory::LegacyFilePath(), legacy_text)
                  .ok());
  // The server was off while the plain file was left behind: reading works.
  std::string stored;
  ASSERT_TRUE(TypingHistory::ReadStored(&stored));
  EXPECT_NE(stored.find("ふるい履歴"), std::string::npos);
  // Switching on loads it and the writer replaces it with the sealed file.
  TypingHistory::Apply(true, 60);
  TypingHistory::RecordTyped("あたらしい", "a.exe", false);
  TypingHistory::FlushForTest();
  EXPECT_FALSE(FileUtil::FileExists(TypingHistory::LegacyFilePath()).ok());
  ASSERT_TRUE(FileUtil::FileExists(TypingHistory::FilePath()).ok());
  ASSERT_TRUE(TypingHistory::ReadStored(&stored));
  EXPECT_NE(stored.find("ふるい履歴"), std::string::npos);
  EXPECT_NE(stored.find("あたらしい"), std::string::npos);
  TypingHistory::Apply(false, 60);
  TypingHistory::FlushForTest();
}

TEST_F(TypingHistoryFileTest, DeleteOneEntry) {
  TypingHistory::Apply(true, 60);
  TypingHistory::RecordTyped("いち", "a.exe", false);
  TypingHistory::FlushForTest();
  std::string stored;
  ASSERT_TRUE(TypingHistory::ReadStored(&stored));
  const std::vector<TypingHistoryEntry> parsed = TypingHistoryLog::Parse(stored);
  ASSERT_EQ(parsed.size(), 1);
  TypingHistory::DeleteEntry(parsed[0].start_ms);
  TypingHistory::FlushForTest();
  EXPECT_FALSE(TypingHistory::ReadStored(&stored));
  TypingHistory::Apply(false, 60);
  TypingHistory::FlushForTest();
}


TEST(TypingHistoryLogTest, NoTopicPiecesAreNotMergedWithOthers) {
  TypingHistoryLog log;
  log.Add(false, "工場の", "a.exe", kT0);
  log.Add(false, "機械", "a.exe", kT0 + 100, false, /*no_topic=*/true);
  log.Add(false, "です", "a.exe", kT0 + 200);
  ASSERT_EQ(log.entries().size(), 3);
  EXPECT_FALSE(log.entries()[0].no_topic);
  EXPECT_TRUE(log.entries()[1].no_topic);
  // The mark is never written to the file.
  EXPECT_EQ(log.Serialize().find("no_topic"), std::string::npos);
  const std::vector<TypingHistoryEntry> parsed =
      TypingHistoryLog::Parse(log.Serialize());
  ASSERT_EQ(parsed.size(), 3);
  EXPECT_EQ(parsed[1].text, "機械");
}

std::string RecentWords(absl::string_view app) {
  std::string out;
  for (const auto& [word, weight] :
       prediction::RecentTypedText::Global().WeightedWords(
           absl::ToUnixMillis(absl::Now()), app, 64)) {
    out += word + ",";
  }
  return out;
}

TEST_F(TypingHistoryFileTest, GivesTheConverterOnlyTypedTopicText) {
  TypingHistory::Apply(false, 60);
  TypingHistory::FlushForTest();
  EXPECT_FALSE(prediction::RecentTypedText::Global().enabled());
  // Off: nothing reaches the converter.
  TypingHistory::RecordTyped("工場の機械", "a.exe", false);
  EXPECT_EQ(RecentWords("a.exe"), "");

  TypingHistory::Apply(true, 60, "bank.exe");
  EXPECT_TRUE(prediction::RecentTypedText::Global().enabled());
  TypingHistory::RecordTyped("工場の機械", "a.exe", false);
  // Deleted text, masked text, no-topic text and excluded apps are left out.
  TypingHistory::RecordDeleted("武道館", "a.exe", true, false);
  TypingHistory::RecordTyped("パスワード", "a.exe", /*mask=*/true);
  TypingHistory::RecordTyped("ライブ", "a.exe", false, /*topic_ok=*/false);
  TypingHistory::RecordTyped("口座番号", "bank.exe", false);
  EXPECT_EQ(RecentWords("a.exe"), "工場,機械,");
  // Typing in an excluded application: nothing is used.
  EXPECT_EQ(RecentWords("bank.exe"), "");
  EXPECT_TRUE(prediction::RecentTypedText::Global().IsExcludedApp("Bank.EXE"));

  // What was stored is read back after a restart of the server.
  TypingHistory::FlushForTest();
  TypingHistory::Apply(true, 60, "bank.exe");
  EXPECT_NE(RecentWords("a.exe").find("機械"), std::string::npos);

  // 履歴を消す: gone at once.
  TypingHistory::Clear();
  EXPECT_EQ(RecentWords("a.exe"), "");
  TypingHistory::Apply(false, 60);
  TypingHistory::FlushForTest();
  EXPECT_FALSE(prediction::RecentTypedText::Global().enabled());
  EXPECT_FALSE(prediction::RecentTypedText::Global().IsExcludedApp("bank.exe"));
}

TEST(TypingHistoryLogTest, CleanAppNameDropsGarbledNames) {
  EXPECT_EQ(TypingHistoryLog::CleanAppName("chrome.exe"), "chrome.exe");
  EXPECT_EQ(TypingHistoryLog::CleanAppName("メモ帳.exe"), "メモ帳.exe");
  EXPECT_EQ(TypingHistoryLog::CleanAppName(""), "");
  EXPECT_EQ(TypingHistoryLog::CleanAppName(std::string("`\x01R\x02", 4)), "");
  EXPECT_EQ(TypingHistoryLog::CleanAppName("\xFF\xFEab"), "");
  EXPECT_EQ(TypingHistoryLog::CleanAppName("\xE3\x81"), "");
  EXPECT_EQ(TypingHistoryLog::CleanAppName("a\xEF\xBF\xBDb"), "");
}

}  // namespace
}  // namespace session
}  // namespace mozc
