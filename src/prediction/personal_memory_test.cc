// Copyright 2026 Run with you contributors (BSD-3-Clause, same terms as Mozc).
// All rights reserved.
//
// Redistribution and use in source and binary forms, with or without
// modification, are permitted provided that the following conditions are
// met:
//
//     * Redistributions of source code must retain the above copyright
// notice, this list of conditions and the following disclaimer.
//     * Redistributions in binary form must reproduce the above
// copyright notice, this list of conditions and the following disclaimer
// in the documentation and/or other materials provided with the
// distribution.
//     * Neither the name of Google Inc. nor the names of its
// contributors may be used to endorse or promote products derived from
// this software without specific prior written permission.
//
// THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
// "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
// LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
// A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
// OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
// SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
// LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
// DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
// THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
// (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
// OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

#include "prediction/personal_memory.h"

#include <string>
#include <vector>

#include "testing/gunit.h"

namespace mozc::prediction {
namespace {

TEST(LooksLikeSecretTest, PasswordsAndTokensButNotProse) {
  EXPECT_TRUE(LooksLikeSecret("hunter2hunter2"));
  EXPECT_TRUE(LooksLikeSecret("Xk9#mQ2!vL"));
  EXPECT_TRUE(LooksLikeSecret("sk-abcdefghijklmnop"));
  EXPECT_FALSE(LooksLikeSecret("短い日本語のメモ"));
  EXPECT_FALSE(LooksLikeSecret("hello world 123"));
  EXPECT_FALSE(LooksLikeSecret("abc123"));  // short
  EXPECT_FALSE(LooksLikeSecret("https://example.com/a?b=1"));
  EXPECT_FALSE(LooksLikeSecret("name@example.com"));
  EXPECT_FALSE(LooksLikeSecret("meetingroom"));  // letters only
}

TEST(AppConversionMemoryTest, AppliesAfterTwoChoicesPerApplication) {
  AppConversionMemory memory;
  // Slack: ito -> 伊藤 twice. Discord: 伊東 twice.
  memory.Record("slack.exe", "いとう", "伊藤", false, 10);
  EXPECT_EQ(memory.Preferred("slack.exe", "いとう"), "");  // only once
  memory.Record("slack.exe", "いとう", "伊藤", false, 11);
  memory.Record("discord.exe", "いとう", "伊東", false, 12);
  memory.Record("discord.exe", "いとう", "伊東", false, 13);
  EXPECT_EQ(memory.Preferred("slack.exe", "いとう"), "伊藤");
  EXPECT_EQ(memory.Preferred("discord.exe", "いとう"), "伊東");
  // Other applications and other readings are not affected.
  EXPECT_EQ(memory.Preferred("notepad.exe", "いとう"), "");
  EXPECT_EQ(memory.Preferred("slack.exe", "さとう"), "");
  EXPECT_EQ(memory.Preferred("", "いとう"), "");
}

TEST(AppConversionMemoryTest, KnowsTheWordOfAChoiceWithAParticle) {
  AppConversionMemory memory;
  memory.Record("a.exe", "ゆのはなの", "湯の花の", true, 1);
  EXPECT_TRUE(memory.ChoseWord("a.exe", "ゆのはな", "湯の花"));
  EXPECT_TRUE(memory.ChoseWord("a.exe", "ゆのはなの", "湯の花の"));
  EXPECT_FALSE(memory.ChoseWord("a.exe", "ゆのはな", "湯の華"));
  EXPECT_FALSE(memory.ChoseWord("a.exe", "ゆのはなが", "湯の花が"));
  EXPECT_FALSE(memory.ChoseWord("b.exe", "ゆのはな", "湯の花"));
  // Something else later: the old choice is over.
  memory.Record("a.exe", "ゆのはなの", "ゆのはなの", true, 2);
  EXPECT_FALSE(memory.ChoseWord("a.exe", "ゆのはな", "湯の花"));
}

TEST(AppConversionMemoryTest, ReportsOnlyTheMomentOfLearning) {
  AppConversionMemory memory;
  EXPECT_FALSE(memory.Record("a.exe", "かのじょ", "かのじょ", false, 1));
  EXPECT_TRUE(memory.Record("a.exe", "かのじょ", "かのじょ", false, 2));
  // Repeating a learned choice is silent.
  EXPECT_FALSE(memory.Record("a.exe", "かのじょ", "かのじょ", false, 3));
  EXPECT_FALSE(memory.Record("a.exe", "かのじょ", "かのじょ", true, 4));
  // A deliberate choice is learned at once.
  EXPECT_TRUE(memory.Record("b.exe", "きょう", "京", true, 5));
}

TEST(AppConversionMemoryTest, DeliberateChoiceCountsAtOnce) {
  AppConversionMemory memory;
  // Returning "かのじょ" to kana after live conversion made it 彼女.
  memory.Record("notepad.exe", "かのじょ", "かのじょ", true, 5);
  EXPECT_EQ(memory.Preferred("notepad.exe", "かのじょ"), "かのじょ");
}

TEST(AppConversionMemoryTest, LatestHabitWins) {
  AppConversionMemory memory;
  for (int i = 0; i < 4; ++i) memory.Record("a.exe", "きょう", "今日", false, i);
  EXPECT_EQ(memory.Preferred("a.exe", "きょう"), "今日");
  // The user now chooses another one twice: the old one has faded.
  memory.Record("a.exe", "きょう", "京", true, 10);
  memory.Record("a.exe", "きょう", "京", true, 11);
  EXPECT_EQ(memory.Preferred("a.exe", "きょう"), "京");
}

TEST(AppConversionMemoryTest, SerializeAndLoadRoundTrip) {
  AppConversionMemory memory;
  memory.Record("slack.exe", "いとう", "伊藤", true, 100);
  memory.Record("chrome.exe#x", "わろた", "笑", true, 101);
  const std::string text = memory.Serialize();
  AppConversionMemory copy;
  EXPECT_EQ(copy.Load(text), 2);
  EXPECT_EQ(copy.Preferred("slack.exe", "いとう"), "伊藤");
  EXPECT_EQ(copy.Preferred("chrome.exe#x", "わろた"), "笑");
  // Broken lines are skipped.
  AppConversionMemory broken;
  EXPECT_EQ(broken.Load("# comment\nnot a row\na\tb\tc\tx\t1\n"), 0);
}

TEST(AppConversionMemoryTest, RefusesLongOrMultilineText) {
  AppConversionMemory memory;
  memory.Record("a.exe", "あ\tい", "x", true, 1);
  memory.Record("a.exe", "あ", "x\ny", true, 1);
  memory.Record("a.exe", std::string(200, 'a'), "x", true, 1);
  memory.Record("", "あ", "x", true, 1);
  EXPECT_EQ(memory.size(), 0);
}

TEST(AppConversionMemoryTest, KeepsAtMostMaxRows) {
  AppConversionMemory memory;
  for (size_t i = 0; i < AppConversionMemory::kMaxRows + 50; ++i) {
    memory.Record("a.exe", "k" + std::to_string(i), "v", true,
                  static_cast<int64_t>(i));
  }
  EXPECT_LE(memory.size(), AppConversionMemory::kMaxRows);
  // The newest is kept.
  EXPECT_EQ(memory.Preferred("a.exe", "k" + std::to_string(
                                           AppConversionMemory::kMaxRows + 49)),
            "v");
}

TEST(MyInfoTest, ExactAndPrefixLookup) {
  MyInfo info;
  EXPECT_EQ(info.Set("# my info\n"
                     "めあど\tme@example.com\tメールアドレス\n"
                     "めーる\tme@example.com\tメールアドレス\n"
                     "でんわ\t090-0000-0000\t電話番号\n"
                     "じゅうしょ\t札幌市北区1-2-3\\n北海ビル101\t住所\n"
                     "bad line\n"),
            4);
  const auto mail = info.Lookup("めあど");
  ASSERT_EQ(mail.size(), 1);
  EXPECT_EQ(mail[0].value, "me@example.com");
  EXPECT_EQ(mail[0].label, "メールアドレス");
  // A prefix of two or more characters matches; one character does not.
  EXPECT_EQ(info.Lookup("でん").size(), 1);
  EXPECT_EQ(info.Lookup("で").size(), 0);
  EXPECT_EQ(info.Lookup("ほげ").size(), 0);
  EXPECT_EQ(info.Lookup("").size(), 0);
  // "\n" in a value is a line break.
  const auto address = info.Lookup("じゅうしょ");
  ASSERT_EQ(address.size(), 1);
  EXPECT_EQ(address[0].value, "札幌市北区1-2-3\n北海ビル101");
  info.Clear();
  EXPECT_EQ(info.size(), 0);
}

TEST(CopyHistoryTest, KeepsNewestFirstAndRespectsCapacity) {
  CopyHistory history(3);
  EXPECT_TRUE(history.Add("one", 1));
  EXPECT_TRUE(history.Add("two", 2));
  EXPECT_TRUE(history.Add("three", 3));
  EXPECT_TRUE(history.Add("four", 4));
  EXPECT_EQ(history.Items(0),
            (std::vector<std::string>{"four", "three", "two"}));
  // The same text moves to the front instead of being doubled.
  history.Add("two", 5);
  EXPECT_EQ(history.Items(0),
            (std::vector<std::string>{"two", "four", "three"}));
  EXPECT_EQ(history.Items(1), (std::vector<std::string>{"two"}));
}

TEST(CopyHistoryTest, IgnoresEmptyLongAndWhenOff) {
  CopyHistory history(5);
  EXPECT_FALSE(history.Add("", 1));
  EXPECT_FALSE(history.Add("  \n\t ", 1));
  EXPECT_FALSE(history.Add(std::string(CopyHistory::kMaxChars + 1, 'a'), 1));
  EXPECT_TRUE(history.Add("  hello  ", 1));
  EXPECT_EQ(history.Items(0), (std::vector<std::string>{"hello"}));
  history.SetCapacity(0);
  EXPECT_TRUE(history.Items(0).empty());
  EXPECT_FALSE(history.Add("x", 2));
}

TEST(CopyHistoryTest, CapacityAndNothingSaved) {
  CopyHistory history(2);
  history.Add("a", 1);
  history.Add("b", 2);
  history.Add("c", 3);
  EXPECT_EQ(history.Items(0), (std::vector<std::string>{"c", "b"}));
  // The same text again moves to the front.
  history.Add("b", 4);
  EXPECT_EQ(history.Items(0), (std::vector<std::string>{"b", "c"}));
  history.SetCapacity(1);
  EXPECT_EQ(history.Items(0), (std::vector<std::string>{"b"}));
  history.Remove("b");
  EXPECT_TRUE(history.Items(0).empty());
  // copy_pins.tsv (the old blue pins of the copy shelf) is not read: a
  // history starts empty whatever is in the profile folder.
  EXPECT_TRUE(CopyHistory(5).Items(0).empty());
}

TEST(CopyHistoryTest, TopicOrderPutsMatchingItemsFirst) {
  CopyHistory history(5);
  history.Add("会議の資料のURL", 1);
  history.Add("旅行の予約番号", 2);
  history.Add("関係ないメモ", 3);
  const auto ordered = history.ItemsForTopic(2, {"会議"});
  ASSERT_EQ(ordered.size(), 2);
  EXPECT_EQ(ordered[0], "会議の資料のURL");
  EXPECT_EQ(ordered[1], "関係ないメモ");  // then the newest
}

TEST(EnglishWordsTest, WordsAndDevApps) {
  EXPECT_TRUE(EnglishWords::IsWord("meeting"));
  EXPECT_TRUE(EnglishWords::IsWord("design"));
  EXPECT_TRUE(EnglishWords::IsWord("review"));
  EXPECT_FALSE(EnglishWords::IsWord("kitsune"));
  EXPECT_FALSE(EnglishWords::IsWord("Meeting"));  // lower case only
  EXPECT_FALSE(EnglishWords::IsWord(""));
  EXPECT_TRUE(EnglishWords::IsWord("yes"));
  EXPECT_FALSE(EnglishWords::IsWord("ok"));  // too short for the list
  EXPECT_TRUE(EnglishWords::IsDevApp("code.exe"));
  EXPECT_TRUE(EnglishWords::IsDevApp("cursor.exe"));
  EXPECT_TRUE(EnglishWords::IsDevApp("windowsterminal.exe"));
  EXPECT_FALSE(EnglishWords::IsDevApp("slack.exe"));
}

TEST(ExtraCandidatesTest, MyInfoCopyHistoryAndEnglish) {
  MyInfo info;
  info.Set("めあど\tme@example.com\tメールアドレス\n"
           "めーる\tme@example.com\tメールアドレス\n");
  CopyHistory history(5);
  history.Add("https://example.com/a", 100);
  history.Add("会議の議題", 101);

  ExtraRequest request;
  request.app = "notepad.exe";
  request.key = "めあど";
  auto extras = ComputeExtraCandidates(request, info, history);
  ASSERT_EQ(extras.size(), 1);
  EXPECT_EQ(extras[0].value, "me@example.com");
  EXPECT_EQ(extras[0].description, "自分の情報：メールアドレス");
  EXPECT_FALSE(extras[0].top);
  request.my_info = false;
  EXPECT_TRUE(ComputeExtraCandidates(request, info, history).empty());

  // Copy history: opened by "こぴー", the topic comes first.
  ExtraRequest copy;
  copy.key = "こぴー";
  copy.topic_words = {"会議"};
  extras = ComputeExtraCandidates(copy, info, history);
  ASSERT_EQ(extras.size(), 2);
  EXPECT_EQ(extras[0].value, "会議の議題");
  EXPECT_EQ(extras[1].value, "https://example.com/a");
  copy.copy_history = false;
  EXPECT_TRUE(ComputeExtraCandidates(copy, info, history).empty());
  EXPECT_TRUE(IsCopyHistoryReading("ぺーすと"));
  EXPECT_FALSE(IsCopyHistoryReading("こぴ"));

  // English: "meeting" typed as romaji gives みーてぃんぐ; the English word
  // follows the top candidate, and goes first in developer tools.
  ExtraRequest english;
  english.app = "winword.exe";
  english.key = "かちぇ";
  english.raw = "cache";
  extras = ComputeExtraCandidates(english, info, history);
  ASSERT_EQ(extras.size(), 1);
  EXPECT_EQ(extras[0].value, "cache");
  EXPECT_FALSE(extras[0].top);
  english.app = "code.exe";
  extras = ComputeExtraCandidates(english, info, history);
  ASSERT_EQ(extras.size(), 1);
  EXPECT_TRUE(extras[0].top);
  // Not when the reading is ordinary Japanese.
  ExtraRequest japanese;
  japanese.app = "code.exe";
  japanese.key = "まけ";
  japanese.raw = "make";
  extras = ComputeExtraCandidates(japanese, info, history);
  ASSERT_EQ(extras.size(), 1);
  EXPECT_FALSE(extras[0].top);
  EXPECT_EQ(extras[0].index, 3);
  // A text about the word lifts it too.
  english.app = "chrome.exe";
  english.topic_words = {"Cache", "会議"};
  extras = ComputeExtraCandidates(english, info, history);
  ASSERT_EQ(extras.size(), 1);
  EXPECT_TRUE(extras[0].top);
  // Letters that are left over are no Japanese.
  ExtraRequest leftover;
  leftover.key = "めえちんg";
  leftover.raw = "meeting";
  extras = ComputeExtraCandidates(leftover, info, history);
  ASSERT_EQ(extras.size(), 1);
  EXPECT_TRUE(extras[0].top);
  // Capitalized first letter keeps its case.
  english.raw = "Cache";
  english.topic_words.clear();
  extras = ComputeExtraCandidates(english, info, history);
  ASSERT_EQ(extras.size(), 1);
  EXPECT_EQ(extras[0].value, "Cache");
  // Not a word, mixed case, ASCII key (alphanumeric mode) or switched off.
  english.raw = "kitsune";
  EXPECT_TRUE(ComputeExtraCandidates(english, info, history).empty());
  english.raw = "meetING";
  EXPECT_TRUE(ComputeExtraCandidates(english, info, history).empty());
  english.raw = "meeting";
  english.key = "meeting";
  EXPECT_TRUE(ComputeExtraCandidates(english, info, history).empty());
  english.key = "みーてぃんぐ";
  english.english = false;
  EXPECT_TRUE(ComputeExtraCandidates(english, info, history).empty());
}

TEST(CopyHistoryTest, RecentItemOnlyWhenJustCopied) {
  CopyHistory history(5);
  history.Add("fresh", 1000);
  EXPECT_EQ(history.RecentItem(1100, 600), "fresh");
  EXPECT_EQ(history.RecentItem(2000, 600), "");
}

TEST(NumberStyleTest, DefaultsFollowJapaneseWriting) {
  const NumberStyle style;
  EXPECT_EQ(FormatNumber("1", style, ""), "１");
  EXPECT_EQ(FormatNumber("12", style, ""), "12");
  EXPECT_EQ(FormatNumber("999", style, ""), "999");
  EXPECT_EQ(FormatNumber("1000", style, ""), "1,000");
  EXPECT_EQ(FormatNumber("25000", style, ""), "25,000");
  EXPECT_EQ(FormatNumber("1234567", style, ""), "1,234,567");
  EXPECT_EQ(FormatNumber("", style, ""), "");
  EXPECT_EQ(FormatNumber("1a", style, ""), "");
}

TEST(NumberStyleTest, NoCommaForYearsCodesAndPhones) {
  const NumberStyle style;
  EXPECT_EQ(FormatNumber("2026", style, ""), "2026");   // a year
  EXPECT_EQ(FormatNumber("1999", style, ""), "1999");
  EXPECT_EQ(FormatNumber("1899", style, ""), "1,899");  // not year-like
  EXPECT_EQ(FormatNumber("2101", style, ""), "2,101");
  EXPECT_EQ(FormatNumber("0312345678", style, ""), "0312345678");  // leading 0
  EXPECT_EQ(FormatNumber("1000001", style, "〒"), "1000001");
  EXPECT_EQ(FormatNumber("1000", style, "v"), "1000");
  EXPECT_EQ(FormatNumber("5678", style, "03-1234-"), "5678");
  EXPECT_EQ(FormatNumber("1000", style, "No."), "1000");
  EXPECT_EQ(FormatNumber("1000", style, "3."), "1000");  // decimal part
  EXPECT_EQ(FormatNumber("1000", style, "https://a.example/p/"), "1000");
  EXPECT_EQ(FormatNumber("1000", style, "価格は"), "1,000");
  EXPECT_EQ(FormatNumber("1000", style, "価格は "), "1,000");
  NumberStyle off;
  off.comma = false;
  off.fullwidth_single = false;
  EXPECT_EQ(FormatNumber("25000", off, ""), "25000");
  EXPECT_EQ(FormatNumber("1", off, ""), "1");
}

TEST(NumberStyleTest, SpreadsheetsDefaultToNoComma) {
  NumberStylePrefs prefs;
  EXPECT_FALSE(prefs.Effective("excel.exe", NumberStyle()).comma);
  EXPECT_TRUE(prefs.Effective("notepad.exe", NumberStyle()).comma);
  // The user's own switch off stays off.
  NumberStyle off;
  off.comma = false;
  EXPECT_FALSE(prefs.Effective("notepad.exe", off).comma);
}

TEST(NumberStyleTest, LearnsCommaRemovalPerApplicationAndTellsOnce) {
  NumberStylePrefs prefs;
  // The proposal was "25,000"; the user keeps choosing "25000" in memo.exe.
  EXPECT_EQ(prefs.Learn("memo.exe", "25000", "25,000", "25000", true), "");
  EXPECT_EQ(prefs.Learn("memo.exe", "25000", "25,000", "25000", true), "");
  EXPECT_EQ(prefs.Learn("memo.exe", "25000", "25,000", "25000", true),
            "カンマなし");
  EXPECT_EQ(prefs.Learn("memo.exe", "25000", "25,000", "25000", true), "");
  EXPECT_FALSE(prefs.Effective("memo.exe", NumberStyle()).comma);
  EXPECT_TRUE(prefs.Effective("slack.exe", NumberStyle()).comma);
  // Going back takes as many corrections (the habit changes slowly).
  for (int i = 0; i < 7; ++i) {
    prefs.Learn("memo.exe", "25000", "25000", "25,000", true);
  }
  EXPECT_TRUE(prefs.Effective("memo.exe", NumberStyle()).comma);
  // A comma the context forbade is not a correction.
  NumberStylePrefs context;
  for (int i = 0; i < 5; ++i) {
    EXPECT_EQ(context.Learn("a.exe", "2026", "2026", "2,026", false), "");
  }
  EXPECT_TRUE(context.Effective("a.exe", NumberStyle()).comma);
}

TEST(NumberStyleTest, LearnsFullWidthSingleDigit) {
  NumberStylePrefs prefs;
  for (int i = 0; i < 2; ++i) prefs.Learn("a.exe", "1", "１", "1", true);
  EXPECT_EQ(prefs.Learn("a.exe", "1", "１", "1", true), "1桁は半角");
  EXPECT_FALSE(prefs.Effective("a.exe", NumberStyle()).fullwidth_single);
  EXPECT_TRUE(prefs.Effective("b.exe", NumberStyle()).fullwidth_single);
}

TEST(NumberStyleTest, SerializeRoundTripAndDescribe) {
  NumberStylePrefs prefs;
  for (int i = 0; i < 3; ++i) prefs.Learn("memo.exe", "25000", "25,000", "25000", true);
  const std::string saved = prefs.Serialize();
  NumberStylePrefs copy;
  EXPECT_EQ(copy.Load(saved), 1);
  EXPECT_FALSE(copy.Effective("memo.exe", NumberStyle()).comma);
  EXPECT_NE(copy.Describe().find("memo.exe\tカンマなし"), std::string::npos);
  EXPECT_EQ(copy.Load("bad\nx\ty\tz\n"), 0);
}

TEST(TypoTest, NormalizeAndDistance) {
  EXPECT_EQ(NormalizeRomaji("saisho"), "saisyo");
  EXPECT_EQ(NormalizeRomaji("shichi"), "siti");
  EXPECT_EQ(NormalizeRomaji("tsuki"), "tuki");
  EXPECT_EQ(TypoDistance("saisyo", "saisyo", 4), 0);
  EXPECT_EQ(TypoDistance("saisyp", "saisyo", 4), 2);   // o -> p: neighbours
  EXPECT_EQ(TypoDistance("saisoy", "saisyo", 4), 2);   // swapped
  EXPECT_EQ(TypoDistance("saisy", "saisyo", 4), 2);    // one letter missing
  EXPECT_EQ(TypoDistance("saisyoo", "saisyo", 4), 2);  // one letter extra
  EXPECT_EQ(TypoDistance("saiyop", "saisyo", 4), 4);   // missing s, extra p
  EXPECT_GT(TypoDistance("zzzzzz", "saisyo", 4), 4);
}

TEST(TypoTest, OnlyWhatWasLearned) {
  TypoLearned learned;
  TypoFix::SetPersistenceEnabled(false);
  TypoFix::Clear();
  TypoRequest request;
  request.raw = "saiyop";
  EXPECT_TRUE(SuggestTypos(request, learned).empty());
  EXPECT_TRUE(learned.Record("saiyop", "最後"));
  EXPECT_FALSE(learned.Record("saiyop", "最後"));  // told only once
  EXPECT_FALSE(learned.Record("a1", "最初"));
  const auto result = SuggestTypos(request, learned);
  ASSERT_EQ(result.size(), 1);
  EXPECT_EQ(result[0].value, "最後");
  EXPECT_TRUE(result[0].learned);
  // Taken back by the user.
  TypoFix::Reject({"saiyop", "最後"});
  EXPECT_TRUE(SuggestTypos(request, learned).empty());
  TypoFix::Clear();
  // Too short, non-letters.
  request.raw = "sa";
  EXPECT_TRUE(SuggestTypos(request, learned).empty());
  request.raw = "sai1op";
  EXPECT_TRUE(SuggestTypos(request, learned).empty());
}

TEST(TypoTest, SerializeRoundTrip) {
  TypoLearned learned;
  learned.Record("saiyop", "最初");
  learned.Record("saiyop", "最初");
  // Any word stays after a restart, not only those of a built-in list.
  learned.Record("tupekku", "スペック");
  const std::string saved = learned.Serialize();
  TypoLearned copy;
  EXPECT_EQ(copy.Load(saved), 2);
  EXPECT_EQ(copy.Lookup("saiyop"), std::vector<std::string>{"最初"});
  EXPECT_EQ(copy.Lookup("tupekku"), std::vector<std::string>{"スペック"});
  EXPECT_EQ(copy.Load("saiyop\t\t1\nx\ty\nab1\tあ\t1\n"), 0);
}

TEST(TypoTest, KanaLetters) {
  for (const char* kana : {"siryou", "kaigin", "zyunnbannwo", "tyotto", "n",
                           "konnnitiha", "kyouhaa", "saiyop"}) {
    EXPECT_EQ(KanaLetters(kana), absl::string_view(kana).size()) << kana;
  }
  EXPECT_EQ(KanaLetters("otukarsamadesu"), 5);
  EXPECT_LT(KanaLetters("kakunnnnin"), 11);
  EXPECT_LT(KanaLetters("mdake"), 5);
}

TEST(TypoTest, OrdinaryTypingOfAnOldFileIsDropped) {
  TypoLearned learned;
  EXPECT_EQ(learned.Load("# sakiyomi: typing slips you corrected\n"
                         "siryou\t資料を\t3\nkaigin\t会議の\t1\n"
                         "otukarsamadesu\tお疲れ様です\t1\n"),
            1);
  EXPECT_TRUE(learned.Lookup("siryou").empty());
  EXPECT_EQ(learned.Lookup("otukarsamadesu"),
            std::vector<std::string>{"お疲れ様です"});
  learned.Record("kaigo", "会議");
  TypoLearned copy;
  EXPECT_EQ(copy.Load(learned.Serialize()), 2);
  EXPECT_EQ(copy.Count("kaigo", "会議"), 1);
}

TEST(AppConversionMemoryTest, ReadingOfAnOldFileNeedsOneMore) {
  AppConversionMemory memory;
  const std::string rows =
      "a.exe\tかいぎ\tかいぎ\t2\t1\na.exe\tまだ\t未だ\t2\t1\n"
      "a.exe\tください\tください\t5\t1\n";
  EXPECT_EQ(memory.Load(rows), 3);
  EXPECT_EQ(memory.Preferred("a.exe", "かいぎ"), "");
  EXPECT_EQ(memory.Preferred("a.exe", "まだ"), "未だ");
  EXPECT_EQ(memory.Preferred("a.exe", "ください"), "ください");
  EXPECT_TRUE(memory.Record("a.exe", "かいぎ", "かいぎ", false, 2));
  AppConversionMemory copy;
  EXPECT_EQ(copy.Load(memory.Serialize()), 3);
  EXPECT_EQ(copy.Preferred("a.exe", "かいぎ"), "かいぎ");
}

TEST(AppConversionMemoryTest, ForgetDropsOtherChoices) {
  AppConversionMemory memory;
  EXPECT_TRUE(memory.Record("a.exe", "まだ", "未だ", true, 1));
  EXPECT_EQ(memory.Preferred("a.exe", "まだ"), "未だ");
  memory.Forget("a.exe", "まだ", "まだ");
  EXPECT_EQ(memory.Preferred("a.exe", "まだ"), "");
  EXPECT_EQ(memory.size(), 0);
}

TEST(EscapeTest, RoundTrip) {
  const std::string text = "a\tb\nc\\d";
  EXPECT_EQ(UnescapeField(EscapeField(text)), text);
  EXPECT_EQ(EscapeField("x\ry"), "xy");
}

}  // namespace
}  // namespace mozc::prediction
