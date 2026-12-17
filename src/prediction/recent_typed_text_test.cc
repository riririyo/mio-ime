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


#include "prediction/recent_typed_text.h"

#include <algorithm>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "absl/strings/string_view.h"
#include "prediction/topic_memory.h"
#include "testing/gunit.h"

namespace mozc::prediction {
namespace {

constexpr int64_t kMinute = 60 * 1000;
constexpr int64_t kNow = 1800000000000;  // some time in 2027

using Piece = RecentTypedText::Piece;

Piece P(int64_t age_ms, const std::string& app, const std::string& text) {
  Piece p;
  p.time_ms = kNow - age_ms;
  p.app = app;
  p.text = text;
  return p;
}

double WeightOf(const std::vector<std::pair<std::string, double>>& words,
                absl::string_view word) {
  for (const auto& [w, weight] : words) {
    if (w == word) return weight;
  }
  return 0.0;
}

bool IsOnList(absl::string_view app, absl::string_view list) {
  return std::string(list).find(std::string(app)) != std::string::npos;
}

// Filler text without content words (hiragana only), `chars` characters.
std::string Filler(size_t chars) {
  std::string out;
  for (size_t i = 0; i < chars; ++i) out += "あ";
  return out;
}

TEST(RecentTypedTextTest, WeightsFollowAgeAndApplication) {
  EXPECT_NEAR(RecentTypedText::PieceWeight(0, true), 0.95, 1e-9);
  // 30 minutes: still about 0.65.
  EXPECT_NEAR(RecentTypedText::PieceWeight(30 * kMinute, true), 0.65, 0.02);
  // Just over 30 minutes: 0.6 (older text, only within the newest 1000
  // characters), never below 0.3.
  EXPECT_NEAR(RecentTypedText::PieceWeight(31 * kMinute, true), 0.6, 0.01);
  EXPECT_NEAR(RecentTypedText::PieceWeight(30 * 24 * 60 * kMinute, true), 0.3,
              1e-9);
  // Another application counts 0.6 of that.
  EXPECT_NEAR(RecentTypedText::PieceWeight(0, false), 0.95 * 0.6, 1e-9);
  // Recent is heavier than old, same app heavier than other app.
  EXPECT_GT(RecentTypedText::PieceWeight(5 * kMinute, true),
            RecentTypedText::PieceWeight(25 * kMinute, true));
  EXPECT_GT(RecentTypedText::PieceWeight(25 * kMinute, true),
            RecentTypedText::PieceWeight(90 * kMinute, true));
  EXPECT_GT(RecentTypedText::PieceWeight(5 * kMinute, true),
            RecentTypedText::PieceWeight(5 * kMinute, false));
}

TEST(RecentTypedTextTest, SameAppIsHeavierThanOtherApp) {
  RecentTypedText text;
  text.Replace({P(kMinute, "slack.exe", "ライブのチケット"),
                P(kMinute, "notepad.exe", "工場の機械")});
  const auto words = text.WeightedWords(kNow, "Notepad.EXE", 32);
  EXPECT_GT(WeightOf(words, "機械"), WeightOf(words, "ライブ"));
  EXPECT_NEAR(WeightOf(words, "機械"),
              RecentTypedText::PieceWeight(kMinute, true), 1e-9);
  EXPECT_NEAR(WeightOf(words, "ライブ"),
              RecentTypedText::PieceWeight(kMinute, false), 1e-9);
}

TEST(RecentTypedTextTest, NewestThousandCharactersCountEvenWhenOld) {
  RecentTypedText text;
  // Two hours ago: a short note about a concert, then nothing for a while.
  text.Replace({P(120 * kMinute, "notepad.exe", "武道館のライブ")});
  auto words = text.WeightedWords(kNow, "notepad.exe", 32);
  EXPECT_GT(WeightOf(words, "武道館"), 0.0);
  EXPECT_LT(WeightOf(words, "武道館"),
            RecentTypedText::PieceWeight(29 * kMinute, true));

  // The same note, but 1000 characters were typed after it (also long ago):
  // outside the window.
  text.Replace({P(180 * kMinute, "notepad.exe", "武道館のライブ"),
                P(120 * kMinute, "notepad.exe", Filler(1000))});
  words = text.WeightedWords(kNow, "notepad.exe", 32);
  EXPECT_EQ(WeightOf(words, "武道館"), 0.0);

  // Everything of the last 30 minutes counts, even beyond 1000 characters.
  text.Replace({P(20 * kMinute, "notepad.exe", "武道館のライブ"),
                P(10 * kMinute, "notepad.exe", Filler(1500))});
  words = text.WeightedWords(kNow, "notepad.exe", 32);
  EXPECT_GT(WeightOf(words, "武道館"), 0.0);
}

TEST(RecentTypedTextTest, RetentionOfModjirecoIsHonoured) {
  RecentTypedText text;
  // モジレコ keeps one hour: text of two hours ago is never used.
  text.Replace({P(120 * kMinute, "a.exe", "武道館のライブ"),
                P(20 * kMinute, "a.exe", "工場の機械")},
               60 * kMinute);
  const auto words = text.WeightedWords(kNow, "a.exe", 32);
  EXPECT_EQ(WeightOf(words, "武道館"), 0.0);
  EXPECT_GT(WeightOf(words, "機械"), 0.0);
}

TEST(RecentTypedTextTest, RepeatedMentionsAddUp) {
  RecentTypedText text;
  text.Replace({P(40 * kMinute, "a.exe", "設定"), P(5 * kMinute, "a.exe", "設定")});
  const auto words = text.WeightedWords(kNow, "a.exe", 32);
  const double w1 = RecentTypedText::PieceWeight(40 * kMinute, true);
  const double w2 = RecentTypedText::PieceWeight(5 * kMinute, true);
  EXPECT_NEAR(WeightOf(words, "設定"), 1 - (1 - w1) * (1 - w2), 1e-9);
  EXPECT_LE(WeightOf(words, "設定"), 1.0);
}

TEST(RecentTypedTextTest, MaskedTextIsNeverUsed) {
  RecentTypedText text;
  // A password (masked by モジレコ) merged with a user name.
  text.Replace({P(kMinute, "a.exe", "ログイン＊＊＊＊＊＊"),
                P(kMinute, "a.exe", "＊＊＊＊")});
  const auto words = text.WeightedWords(kNow, "a.exe", 32);
  EXPECT_GT(WeightOf(words, "ログイン"), 0.0);
  for (const auto& [w, weight] : words) {
    EXPECT_EQ(w.find("＊"), std::string::npos) << w;
  }
  EXPECT_EQ(text.RecentText(kNow, "a.exe", 100, ""), "ログイン");
}

TEST(RecentTypedTextTest, ExcludedApplicationsAreLeftOut) {
  RecentTypedText text;
  text.Replace({P(kMinute, "notepad.exe", "工場の機械")});
  text.SetExcludedApps("keepass.exe", &IsOnList);
  // Typing in an excluded application: nothing is read.
  EXPECT_TRUE(text.WeightedWords(kNow, "keepass.exe", 32).empty());
  EXPECT_EQ(text.RecentText(kNow, "keepass.exe", 100, ""), "");
  EXPECT_TRUE(text.IsExcludedApp("keepass.exe"));
  EXPECT_FALSE(text.IsExcludedApp("notepad.exe"));
  EXPECT_FALSE(text.WeightedWords(kNow, "notepad.exe", 32).empty());
}

TEST(RecentTypedTextTest, OffMeansNothing) {
  RecentTypedText text;
  EXPECT_FALSE(text.enabled());
  EXPECT_TRUE(text.WeightedWords(kNow, "a.exe", 32).empty());
  text.Replace({P(kMinute, "a.exe", "工場の機械")});
  EXPECT_TRUE(text.enabled());
  text.SetExcludedApps("b.exe", &IsOnList);
  text.Disable();
  EXPECT_FALSE(text.enabled());
  EXPECT_TRUE(text.empty());
  EXPECT_TRUE(text.WeightedWords(kNow, "a.exe", 32).empty());
  EXPECT_EQ(text.RecentText(kNow, "a.exe", 100, ""), "");
  // The exclusion list belongs to モジレコ: off, nothing is excluded.
  EXPECT_FALSE(text.IsExcludedApp("b.exe"));
}

TEST(RecentTypedTextTest, KeepsOnlyTheNewestCharacters) {
  RecentTypedText text;
  text.Replace({P(5 * kMinute, "a.exe", "古い機械"),
                P(kMinute, "a.exe", Filler(RecentTypedText::kMaxChars))});
  EXPECT_EQ(WeightOf(text.WeightedWords(kNow, "a.exe", 32), "機械"), 0.0);
}

TEST(RecentTypedTextTest, RecentTextIsSameAppRecentAndWithoutTheField) {
  RecentTypedText text;
  text.Replace({P(45 * kMinute, "a.exe", "古い話。"),
                P(20 * kMinute, "b.exe", "ほかのアプリ。"),
                P(10 * kMinute, "a.exe", "工場の機械が止まった。"),
                P(1 * kMinute, "a.exe", "部品を交換した。")});
  // Older than 30 minutes and other apps are left out.
  EXPECT_EQ(text.RecentText(kNow, "a.exe", 100, ""),
            "工場の機械が止まった。\n部品を交換した。");
  // The field already shows the newest piece: not twice.
  EXPECT_EQ(text.RecentText(kNow, "a.exe", 100, "部品を交換した。"),
            "工場の機械が止まった。");
  // The field shows the end of the newest piece only.
  EXPECT_EQ(text.RecentText(kNow, "a.exe", 100, "交換した。"),
            "工場の機械が止まった。\n部品を");
  // At most max_chars characters, newest kept.
  EXPECT_EQ(text.RecentText(kNow, "a.exe", 5, ""), "交換した。");
  EXPECT_EQ(text.RecentText(kNow, "", 100, ""), "");
}

TEST(RecentTypedTextTest, TopicWordsLeaveOutNames) {
  const auto words = [](absl::string_view text) {
    return RecentTypedText::TopicWords(text);
  };
  const auto plain = [](absl::string_view text) {
    return TopicMemory::ExtractWords(text);
  };
  EXPECT_EQ(words("小川さんと会議の資料を作った"), plain("と会議の資料を作った"));
  EXPECT_EQ(words("田中様、仕様書を送ります"), plain("、仕様書を送ります"));
  EXPECT_EQ(words("仕様が変わった"), plain("仕様が変わった"));
  EXPECT_EQ(words("マイクくんとライブに行った"), plain("とライブに行った"));
  EXPECT_EQ(words("工場の機械が止まった"), plain("工場の機械が止まった"));
  // The name is gone, the topic stays.
  const std::vector<std::string> w = words("小川さんと会議の資料を作った");
  EXPECT_EQ(std::count(w.begin(), w.end(), "小川"), 0);
  EXPECT_EQ(std::count(w.begin(), w.end(), "会議"), 1);
}

}  // namespace
}  // namespace mozc::prediction
