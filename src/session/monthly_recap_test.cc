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
  d.AddCommit("ありがとうございます", "a\tb.exe");
  d.AddCommit("ありがとうございます", "a\tb.exe");
  const RecapData r = RecapData::Parse(d.Serialize());
  EXPECT_EQ(r.month(), "2026-11");
  EXPECT_TRUE(r.notified());
  EXPECT_EQ(r.keys_saved(), 120);
  EXPECT_EQ(r.next_word_picks(), 1);
  EXPECT_EQ(r.chars(), d.chars());
  ASSERT_EQ(r.TopApps(3).size(), 1);
  EXPECT_EQ(r.TopApps(3)[0].first, "a\tb.exe");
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

class MonthlyRecapFileTest : public testing::TestWithTempUserProfile {
 protected:
  void SetUp() override {
    MonthlyRecap::ResetForTest();
    month_ = "2026-11";
    notices_ = 0;
    MonthlyRecap::SetMonthForTesting([this] { return month_; });
    MonthlyRecap::SetNoticeForTesting([this] { ++notices_; });
  }
  void TearDown() override {
    MonthlyRecap::Apply(false, "");
    MonthlyRecap::ResetForTest();
  }
  std::string month_;
  int notices_ = 0;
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
  EXPECT_EQ(notices_, 0);

  month_ = "2026-12";
  MonthlyRecap::RecordCommit("おはよう", "a.exe");
  EXPECT_EQ(notices_, 1);
  ASSERT_TRUE(MonthlyRecap::ReadStored(true, &text));
  const RecapData prev = RecapData::Parse(text);
  EXPECT_EQ(prev.month(), "2026-11");
  EXPECT_EQ(prev.keys_saved(), 30);
  EXPECT_GE(prev.chars(), 400);
  MonthlyRecap::RecordCommit("つづき", "a.exe");
  EXPECT_EQ(notices_, 1);
  MonthlyRecap::FlushForTest();
  ASSERT_TRUE(MonthlyRecap::ReadStored(false, &text));
  EXPECT_EQ(RecapData::Parse(text).month(), "2026-12");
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

}  // namespace
}  // namespace session
}  // namespace mozc
