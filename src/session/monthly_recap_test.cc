// Copyright 2026 sakiyomi contributors (BSD-3-Clause, same terms as Mozc).

#include "session/monthly_recap.h"

#include <algorithm>
#include <string>
#include <vector>

#include "base/file_util.h"
#include "testing/gunit.h"
#include "testing/mozctest.h"

namespace mozc {
namespace session {
namespace {

TEST(RecapDataTest, TokenizeFindsWordsAndShortPhrases) {
  std::vector<std::string> words, phrases;
  RecapData::Tokenize("お疲れ様です。会議のスケジュールをChromeで確認します",
                      &words, &phrases);
  EXPECT_NE(std::find(words.begin(), words.end(), "会議"), words.end());
  EXPECT_NE(std::find(words.begin(), words.end(), "スケジュール"),
            words.end());
  EXPECT_NE(std::find(words.begin(), words.end(), "chrome"), words.end());
  EXPECT_NE(std::find(phrases.begin(), phrases.end(), "お疲れ様です"),
            phrases.end());
}

TEST(RecapDataTest, CountsAndTopLists) {
  RecapData d;
  d.set_month("2026-11");
  for (int i = 0; i < 4; ++i) d.AddCommit("会議の資料です", "chrome.exe");
  d.AddCommit("お疲れ様です", "notepad.exe");
  d.AddCommit("お疲れ様です", "notepad.exe");
  d.AddCommit("お疲れ様です", "notepad.exe");
  EXPECT_EQ(d.chars(), 4 * 7 + 3 * 6);
  const auto words = d.TopWords(5);
  ASSERT_FALSE(words.empty());
  // Words typed once are not listed.
  for (const auto& w : words) EXPECT_GE(w.second, 2);
  const auto phrases = d.TopPhrases(5);
  ASSERT_FALSE(phrases.empty());
  EXPECT_EQ(phrases[0].first, "会議の資料です");
  EXPECT_EQ(phrases[0].second, 4);
  const auto apps = d.TopApps(5);
  ASSERT_EQ(apps.size(), 2);
  EXPECT_EQ(apps[0].first, "chrome.exe");
}

TEST(RecapDataTest, LongSentencesOnlyAddCharacters) {
  RecapData d;
  const std::string sentence =
      "これは十五文字を超えるとても長い一つながりの文章でありまして区切りがありません";
  d.AddCommit(sentence, "a.exe");
  d.AddCommit(sentence, "a.exe");
  d.AddCommit(sentence, "a.exe");
  EXPECT_GT(d.chars(), 0);
  for (const auto& p : d.TopPhrases(10, 1)) {
    EXPECT_LE(p.first.size(), 14 * 3) << p.first;
  }
  const std::string saved = d.Serialize();
  EXPECT_EQ(saved.find(sentence), std::string::npos);
}

TEST(RecapDataTest, SerializeParseRoundTrip) {
  RecapData d;
  d.set_month("2026-11");
  d.set_notified(true);
  d.AddKeysSaved(120);
  d.AddNextWordPick();
  d.AddCommit("ありがとうございます", "a\\b.exe");
  d.AddCommit("ありがとうございます", "a\\b.exe");
  const RecapData r = RecapData::Parse(d.Serialize());
  EXPECT_EQ(r.month(), "2026-11");
  EXPECT_TRUE(r.notified());
  EXPECT_EQ(r.keys_saved(), 120);
  EXPECT_EQ(r.next_word_picks(), 1);
  EXPECT_EQ(r.chars(), d.chars());
  ASSERT_EQ(r.TopApps(3).size(), 1);
  EXPECT_EQ(r.TopApps(3)[0].first, "a\\b.exe");
  EXPECT_EQ(r.TopPhrases(3, 2).size(), 1);
}

TEST(RecapDataTest, TrackedWordsStayBounded) {
  RecapData d;
  for (int i = 0; i < 5000; ++i) {
    d.AddCommit("語" + std::to_string(i) + "漢字" + std::string(1, 'a' + i % 26) +
                    "xyz" + std::to_string(i),
                "a.exe");
  }
  EXPECT_LE(d.Serialize().size(), 40000u);
}

TEST(RecapDataTest, PaperbackConversion) {
  EXPECT_DOUBLE_EQ(RecapData::Paperbacks(250000), 2.5);
}

TEST(RecapDataTest, ManyMonthsRoundTripAndMerge) {
  RecapData a, b, c;
  a.set_month("2026-10");
  a.AddCommit("会議の資料です。会議の資料です。", "slack.exe");
  b.set_month("2026-11");
  b.AddCommit("確認お願いします。確認お願いします。", "notepad.exe");
  c.set_month("2026-11");  // same month again: the first one wins
  c.AddCommit("べつの", "x.exe");
  const std::vector<RecapData> parsed =
      RecapData::ParseMany(RecapData::SerializeMany({a, b}));
  ASSERT_EQ(parsed.size(), 2);
  EXPECT_EQ(parsed[0].month(), "2026-10");
  EXPECT_EQ(parsed[1].month(), "2026-11");
  EXPECT_EQ(parsed[1].chars(), b.chars());
  EXPECT_TRUE(RecapData::ParseMany("").empty());

  const std::vector<RecapData> merged =
      RecapData::MergeMonths({a, b, c, RecapData()}, 12);
  ASSERT_EQ(merged.size(), 2);
  EXPECT_EQ(merged[0].month(), "2026-11");  // newest first
  EXPECT_EQ(merged[0].chars(), b.chars());
  EXPECT_EQ(merged[1].month(), "2026-10");
  EXPECT_EQ(RecapData::MergeMonths({a, b}, 1).size(), 1);
}

TEST(RecapDataTest, CompareWithTheMonthBefore) {
  RecapData before, now;
  before.set_month("2026-10");
  now.set_month("2026-11");
  for (int i = 0; i < 10; ++i) before.AddCommit("会議です", "slack.exe");
  for (int i = 0; i < 10; ++i) before.AddCommit("資料です", "notepad.exe");
  for (int i = 0; i < 20; ++i) now.AddCommit("会議です", "slack.exe");
  for (int i = 0; i < 10; ++i) now.AddCommit("確認です", "chrome.exe");
  const RecapData::Comparison c = now.CompareWith(before);
  EXPECT_EQ(c.chars_diff, now.chars() - before.chars());
  ASSERT_TRUE(c.has_percent);
  EXPECT_EQ(c.percent, 50);
  ASSERT_GE(c.apps.size(), 2);
  EXPECT_EQ(c.apps[0].app, "slack.exe");
  EXPECT_EQ(c.apps[0].now_percent, 67);
  EXPECT_EQ(c.apps[0].before_percent, 50);
  EXPECT_EQ(c.apps[1].app, "chrome.exe");
  EXPECT_EQ(c.apps[1].before_percent, 0);
  ASSERT_EQ(c.new_words.size(), 1);
  EXPECT_EQ(c.new_words[0], "確認");

  const RecapData::Comparison none = now.CompareWith(RecapData());
  EXPECT_FALSE(none.has_percent);
  EXPECT_EQ(none.chars_diff, now.chars());
}

class MonthlyRecapFileTest : public testing::TestWithTempUserProfile {
 protected:
  void SetUp() override {
    MonthlyRecap::ResetForTest();
    month_ = "2026-11";
    MonthlyRecap::SetMonthForTesting([this] { return month_; });
  }
  void TearDown() override {
    MonthlyRecap::Apply(false, "");
    MonthlyRecap::ResetForTest();
  }
  std::string month_;
};

TEST_F(MonthlyRecapFileTest, OffRecordsNothing) {
  MonthlyRecap::Apply(false, "");
  MonthlyRecap::RecordCommit("会議の資料です", "a.exe");
  MonthlyRecap::FlushForTest();
  EXPECT_FALSE(FileUtil::FileExists(MonthlyRecap::FilePath(false)).ok());
}

TEST_F(MonthlyRecapFileTest, MonthEndMovesDataAndAnnouncesOnce) {
  MonthlyRecap::Apply(true, "");
  std::string long_text;
  for (int i = 0; i < 60; ++i) long_text += "会議の資料です。";
  MonthlyRecap::RecordCommit(long_text, "a.exe");
  MonthlyRecap::RecordKeysSaved(30);
  MonthlyRecap::FlushForTest();
  std::string text;
  ASSERT_TRUE(MonthlyRecap::ReadStored(false, &text));
  EXPECT_EQ(RecapData::Parse(text).month(), "2026-11");
  EXPECT_FALSE(MonthlyRecap::TakeNotice());

  month_ = "2026-12";
  MonthlyRecap::RecordCommit("おはよう", "a.exe");
  EXPECT_TRUE(MonthlyRecap::TakeNotice());
  ASSERT_TRUE(MonthlyRecap::ReadStored(true, &text));
  const RecapData prev = RecapData::Parse(text);
  EXPECT_EQ(prev.month(), "2026-11");
  EXPECT_EQ(prev.keys_saved(), 30);
  EXPECT_GE(prev.chars(), 400);
  MonthlyRecap::RecordCommit("つづき", "a.exe");
  EXPECT_FALSE(MonthlyRecap::TakeNotice());
  MonthlyRecap::FlushForTest();
  ASSERT_TRUE(MonthlyRecap::ReadStored(false, &text));
  EXPECT_EQ(RecapData::Parse(text).month(), "2026-12");
}

TEST_F(MonthlyRecapFileTest, ShortMonthIsAnnouncedToo) {
  MonthlyRecap::Apply(true, "");
  MonthlyRecap::RecordCommit("おはよう", "a.exe");
  MonthlyRecap::FlushForTest();
  month_ = "2026-12";
  MonthlyRecap::RecordCommit("こんにちは", "a.exe");
  EXPECT_TRUE(MonthlyRecap::TakeNotice());
  std::string text;
  ASSERT_TRUE(MonthlyRecap::ReadStored(true, &text));
  EXPECT_EQ(RecapData::Parse(text).month(), "2026-11");
}

TEST_F(MonthlyRecapFileTest, MonthEndIsAnnouncedWithoutTyping) {
  MonthlyRecap::Apply(true, "");
  MonthlyRecap::RecordCommit("おはよう", "a.exe");
  MonthlyRecap::CheckMonthEnd();
  EXPECT_FALSE(MonthlyRecap::TakeNotice());
  month_ = "2026-12";
  MonthlyRecap::CheckMonthEnd();
  EXPECT_TRUE(MonthlyRecap::TakeNotice());
  std::string text;
  ASSERT_TRUE(MonthlyRecap::ReadStored(true, &text));
  EXPECT_EQ(RecapData::Parse(text).month(), "2026-11");
  MonthlyRecap::CheckMonthEnd();
  MonthlyRecap::RecordCommit("こんにちは", "a.exe");
  EXPECT_FALSE(MonthlyRecap::TakeNotice());
}

// The month ended, the PC was turned off before the next key.
TEST_F(MonthlyRecapFileTest, NoticeWaitsForTheNextStart) {
  MonthlyRecap::Apply(true, "");
  MonthlyRecap::RecordCommit("おはよう", "a.exe");
  month_ = "2026-12";
  MonthlyRecap::CheckMonthEnd();
  MonthlyRecap::ResetForTest();
  MonthlyRecap::SetMonthForTesting([this] { return month_; });
  MonthlyRecap::Apply(true, "");
  EXPECT_TRUE(MonthlyRecap::TakeNotice());
  EXPECT_FALSE(MonthlyRecap::TakeNotice());
  // Announced: a later start says nothing.
  MonthlyRecap::ResetForTest();
  MonthlyRecap::SetMonthForTesting([this] { return month_; });
  MonthlyRecap::Apply(true, "");
  EXPECT_FALSE(MonthlyRecap::TakeNotice());
}

TEST_F(MonthlyRecapFileTest, MonthEndCheckDoesNothingWhileOff) {
  MonthlyRecap::Apply(false, "");
  month_ = "2026-12";
  MonthlyRecap::CheckMonthEnd();
  EXPECT_FALSE(MonthlyRecap::TakeNotice());
  EXPECT_FALSE(FileUtil::FileExists(MonthlyRecap::FilePath(false)).ok());
}

TEST_F(MonthlyRecapFileTest, ExcludedAppsAndDeleteAll) {
  MonthlyRecap::Apply(true, "bank.exe");
  MonthlyRecap::RecordCommit("ひみつのこうざばんごう", "BANK.exe");
  MonthlyRecap::RecordCommit("ふつうのぶんしょう", "a.exe");
  MonthlyRecap::FlushForTest();
  std::string text;
  ASSERT_TRUE(MonthlyRecap::ReadStored(false, &text));
  EXPECT_EQ(text.find("bank"), std::string::npos);
  EXPECT_EQ(text.find("BANK"), std::string::npos);
  MonthlyRecap::DeleteAll();
  EXPECT_FALSE(MonthlyRecap::ReadStored(false, &text));
  EXPECT_FALSE(MonthlyRecap::ReadStored(true, &text));
}

TEST_F(MonthlyRecapFileTest, FinishedMonthsAreKeptForTheComparison) {
  MonthlyRecap::Apply(true, "");
  std::string long_text;
  for (int i = 0; i < 60; ++i) long_text += "会議の資料です。";
  const char* months[] = {"2026-09", "2026-10", "2026-11", "2026-12"};
  for (const char* m : months) {
    month_ = m;
    MonthlyRecap::RecordCommit(long_text, "a.exe");
  }
  MonthlyRecap::FlushForTest();
  const std::vector<RecapData> stored = MonthlyRecap::StoredMonths();
  ASSERT_EQ(stored.size(), 4);
  EXPECT_EQ(stored[0].month(), "2026-12");  // this month so far
  EXPECT_EQ(stored[1].month(), "2026-11");
  EXPECT_EQ(stored[3].month(), "2026-09");
  EXPECT_TRUE(FileUtil::FileExists(MonthlyRecap::ArchivePath()).ok());

  MonthlyRecap::DeleteAll();
  EXPECT_TRUE(MonthlyRecap::StoredMonths().empty());
  EXPECT_FALSE(FileUtil::FileExists(MonthlyRecap::ArchivePath()).ok());
}

TEST_F(MonthlyRecapFileTest, ArchiveKeepsOneYear) {
  MonthlyRecap::Apply(true, "");
  std::string long_text;
  for (int i = 0; i < 60; ++i) long_text += "会議の資料です。";
  for (int i = 1; i <= 15; ++i) {
    month_ = (i <= 12 ? "2025-" : "2026-") +
             std::string(((i - 1) % 12 + 1) < 10 ? "0" : "") +
             std::to_string((i - 1) % 12 + 1);
    MonthlyRecap::RecordCommit(long_text, "a.exe");
  }
  MonthlyRecap::FlushForTest();
  const std::vector<RecapData> stored = MonthlyRecap::StoredMonths();
  // This month plus 12 finished months.
  ASSERT_EQ(stored.size(), MonthlyRecap::kKeptMonths + 1);
  EXPECT_EQ(stored.front().month(), "2026-03");
  EXPECT_EQ(stored.back().month(), "2025-03");
}

TEST(RecapDataTest, GarbledAppNamesAreDropped) {
  const RecapData r = RecapData::Parse(
      "month\t2026-12\nchars\t10\n"
      "app\tchrome.exe\t8\n"
      "app\t`\x01R\x02\x03\t1\n"
      "app\t\xFF\xFE\x80\t1\n");
  const auto apps = r.TopApps(5);
  ASSERT_EQ(apps.size(), 1u);
  EXPECT_EQ(apps[0].first, "chrome.exe");
  RecapData d;
  d.AddCommit("こんにちは", std::string("\x01\x02", 2));
  EXPECT_TRUE(d.TopApps(5).empty());
  EXPECT_EQ(d.chars(), 5);
}

}  // namespace
}  // namespace session
}  // namespace mozc
