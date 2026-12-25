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

#include "prediction/typo_answer.h"

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "absl/strings/ascii.h"
#include "absl/strings/string_view.h"
#include "composer/table.h"
#include "prediction/english_words.h"
#include "prediction/typo_search.h"
#include "protocol/commands.pb.h"
#include "protocol/config.pb.h"
#include "testing/gunit.h"

namespace mozc::prediction {
namespace {

class TypoAnswerTest : public testing::Test {
 protected:
  void SetUp() override {
    table_.InitializeWithRequestAndConfig(commands::Request(),
                                          config::Config());
  }
  // A converter that knows a few readings; everything else is expensive.
  TypoCostFn Cost() {
    return [this](absl::string_view kana) -> std::optional<TypoPath> {
      const auto it = known_.find(std::string(kana));
      if (it != known_.end()) return it->second;
      return TypoPath{static_cast<int>(kana.size() / 3) * 4000,
                      std::string(kana),
                      {}};
    };
  }
  composer::Table table_;
  std::map<std::string, TypoPath> known_;
};

TEST_F(TypoAnswerTest, Reading) {
  EXPECT_EQ(RomajiReading(table_, "iroiro"), "いろいろ");
  EXPECT_EQ(RomajiReading(table_, "kann"), "かん");
  EXPECT_EQ(RomajiReading(table_, "kan"), "かん");
  EXPECT_EQ(RomajiReading(table_, "kas"), "");
  EXPECT_LT(KanaCost("かいぎ"), KanaCost("ぎぬぱ"));
}

TEST_F(TypoAnswerTest, OneSlip) {
  known_["べき"] = {3000, "べき", {2}};
  const auto answers =
      FindTypoAnswers(table_, "baki", Cost(), nullptr, TypoAnswerOptions());
  ASSERT_FALSE(answers.empty());
  EXPECT_EQ(answers[0].value, "べき");
  EXPECT_EQ(answers[0].raw, "beki");
  EXPECT_EQ(answers[0].kind, SlipKind::kVowel);
  EXPECT_TRUE(answers[0].sure);
}

TEST_F(TypoAnswerTest, NothingForGoodText) {
  known_["かいぎ"] = {3500, "会議", {3}};
  EXPECT_TRUE(
      FindTypoAnswers(table_, "kaigi", Cost(), nullptr, TypoAnswerOptions())
          .empty());
}

TEST_F(TypoAnswerTest, TheModelDecidesCloseCases) {
  known_["いらんなばあい"] = {13000, "いらんな場合", {4, 3}};
  known_["いろんなばあい"] = {10000, "いろんな場合", {4, 3}};
  const auto alone = FindTypoAnswers(table_, "irannnabaai", Cost(), nullptr,
                                     TypoAnswerOptions());
  for (const TypoAnswer& answer : alone) EXPECT_FALSE(answer.sure);
  // One nat a character, and 10 more for the odd reading.
  const ReadingScoreFn score = [](const std::vector<ReadingPart>& parts,
                                  std::vector<std::vector<double>>* scores) {
    for (const ReadingPart& part : parts) {
      std::vector<double> line(part.rest.size() / 3, -1.0);
      if ((part.prefix + part.rest).find("いらんな") != std::string::npos) {
        line[0] -= 10;
      }
      scores->push_back(line);
    }
    return true;
  };
  const auto asked = FindTypoAnswers(table_, "irannnabaai", Cost(), score,
                                     TypoAnswerOptions());
  ASSERT_FALSE(asked.empty());
  EXPECT_EQ(asked[0].value, "いろんな場合");
  EXPECT_TRUE(asked[0].sure);
}

TEST_F(TypoAnswerTest, English) {
  known_["きょうは"] = {5000, "今日は", {4}};
  known_["がある"] = {3000, "がある", {3}};
  auto answers = FindTypoAnswers(table_, "yes", Cost(), nullptr,
                                 TypoAnswerOptions());
  ASSERT_FALSE(answers.empty());
  EXPECT_EQ(answers[0].value, "yes");
  EXPECT_EQ(answers[0].kind, SlipKind::kEnglish);
  answers = FindTypoAnswers(table_, "kyouhameetinggaaru", Cost(), nullptr,
                            TypoAnswerOptions());
  ASSERT_FALSE(answers.empty());
  EXPECT_EQ(answers[0].value, "今日はmeetingがある");
  TypoAnswerOptions off;
  off.english = false;
  for (const TypoAnswer& answer :
       FindTypoAnswers(table_, "yes", Cost(), nullptr, off)) {
    EXPECT_NE(answer.kind, SlipKind::kEnglish);
  }
}

TEST_F(TypoAnswerTest, EnglishWithASlip) {
  const auto first = [&](absl::string_view raw) {
    const auto answers =
        FindTypoAnswers(table_, raw, Cost(), nullptr, TypoAnswerOptions());
    return answers.empty() ? std::string() : answers[0].value;
  };
  EXPECT_EQ(first("desgin"), "design");
  EXPECT_EQ(first("projcet"), "project");
  EXPECT_EQ(first("googel"), "Google");
  EXPECT_EQ(first("ok"), "OK");
}

TEST_F(TypoAnswerTest, EnglishAsTypedComesBeforeASlip) {
  known_["のちおん"] = {10700, "後音", {2, 4}};
  known_["のちの"] = {3500, "後の", {3}};
  // The model likes the common Japanese word.
  const ReadingScoreFn model = [](const std::vector<ReadingPart>& parts,
                                  std::vector<std::vector<double>>* scores) {
    scores->clear();
    for (const ReadingPart& part : parts) {
      const bool common = part.prefix + part.rest == "のちの";
      scores->push_back(
          std::vector<double>(part.rest.size() / 3, common ? -0.5 : -4.0));
    }
    return true;
  };
  for (const ReadingScoreFn& score : {ReadingScoreFn(), model}) {
    const auto answers = FindTypoAnswers(table_, "notion", Cost(), score,
                                         TypoAnswerOptions());
    ASSERT_FALSE(answers.empty());
    EXPECT_EQ(answers[0].value, "notion");
    EXPECT_TRUE(answers[0].sure);
  }
}

// Letters without a vowel are an abbreviation, not a slip: dvdを, pcが.
TEST_F(TypoAnswerTest, Abbreviations) {
  const auto first = [&](absl::string_view raw) {
    const auto answers =
        FindTypoAnswers(table_, raw, Cost(), nullptr, TypoAnswerOptions());
    return answers.empty() ? std::string()
                           : absl::AsciiStrToLower(answers[0].value);
  };
  known_["をみる"] = {3000, "を見る", {3}};
  known_["がこわれた"] = {4000, "が壊れた", {5}};
  known_["ばこわれた"] = {4000, "ば壊れた", {5}};
  EXPECT_EQ(first("dvdwomiru"), "dvdを見る");
  EXPECT_EQ(first("pcgakowareta"), "pcが壊れた");
  // A word written with a hyphen.
  EXPECT_EQ(first("wi-fi"), "wi-fi");
  EXPECT_EQ(first("e-mail"), "e-mail");
}

// The kana after an English word are not converted as the start of a text:
// alone, に comes out as 2.
TEST_F(TypoAnswerTest, ParticleAfterAnEnglishWord) {
  known_["に"] = {1500, "2", {1}};
  known_["これに"] = {3000, "これに", {3}};
  const auto answers =
      FindTypoAnswers(table_, "frankni", Cost(), nullptr, TypoAnswerOptions());
  ASSERT_FALSE(answers.empty());
  EXPECT_EQ(answers[0].value, "frankに");
}

// The model is asked how usual the letters are read one by one: NTTは is as
// likely as えぬてぃーてぃーは.
TEST_F(TypoAnswerTest, LettersReadOneByOne) {
  known_["は"] = {1500, "は", {1}};
  known_["をさす"] = {4000, "を挿す", {3}};
  known_["のようりょう"] = {5000, "の容量", {6}};
  known_["はすごい"] = {4000, "はすごい", {4}};
  known_["ぬすをさす"] = {9000, "主を挿す", {5}};
  double letters = -0.1;
  const ReadingScoreFn score = [&](const std::vector<ReadingPart>& parts,
                                   std::vector<std::vector<double>>* scores) {
    for (const ReadingPart& part : parts) {
      const bool spoken =
          (part.prefix + part.rest).find("ー") != std::string::npos;
      scores->push_back(std::vector<double>(part.rest.size() / 3,
                                            spoken ? letters : -2.0));
    }
    return true;
  };
  const auto first = [&](absl::string_view raw) {
    const auto answers =
        FindTypoAnswers(table_, raw, Cost(), score, TypoAnswerOptions());
    return answers.empty() ? std::string() : answers[0].value;
  };
  EXPECT_EQ(first("ssdnoyouryou"), "SSDの容量");
  EXPECT_EQ(first("usbwosasu"), "USBを挿す");
  // "tha" is no てゃ here.
  EXPECT_EQ(first("ntthasugoi"), "NTTはすごい");
  // No abbreviation the model knows.
  letters = -8.0;
  EXPECT_NE(first("uszwosasu"), "USZを挿す");
}

TEST_F(TypoAnswerTest, ALaughIsNoSlip) {
  known_["すごい"] = {3000, "すごい", {3}};
  known_["すごいわ"] = {3500, "すごいわ", {4}};
  for (const absl::string_view raw : {"sugoiw", "sugoiwww"}) {
    EXPECT_TRUE(
        FindTypoAnswers(table_, raw, Cost(), nullptr, TypoAnswerOptions())
            .empty())
        << raw;
  }
  // show and window are words.
  const auto answers = FindTypoAnswers(table_, "window", Cost(), nullptr,
                                       TypoAnswerOptions());
  ASSERT_FALSE(answers.empty());
  EXPECT_EQ(answers[0].value, "window");
}

// The model is asked about a dear slip only when the typed text reads oddly.
TEST_F(TypoAnswerTest, AsksAboutADearSlipOfAnOddReading) {
  int asked = 0;
  const ReadingScoreFn score = [&](const std::vector<ReadingPart>& parts,
                                   std::vector<std::vector<double>>* scores) {
    ++asked;
    scores->assign(parts.size(), std::vector<double>(1, 0.0));
    return true;
  };
  known_["このほん"] = {5900, "この本", {2, 2}};
  known_["このひん"] = {7500, "この品", {2, 2}};
  FindTypoAnswers(table_, "konohinn", Cost(), score, TypoAnswerOptions());
  EXPECT_GT(asked, 0);
  asked = 0;
  known_["このほん"] = {3400, "この本", {2, 2}};
  known_["このひん"] = {5000, "この品", {2, 2}};
  FindTypoAnswers(table_, "konohinn", Cost(), score, TypoAnswerOptions());
  EXPECT_EQ(asked, 0);
}

// Letters are left over, so there is a slip or an English word: an everyday
// word as it is comes first, whatever the model says about まいの.
TEST_F(TypoAnswerTest, EverydayEnglishBeforeJapanese) {
  const ReadingScoreFn score = [](const std::vector<ReadingPart>& parts,
                                  std::vector<std::vector<double>>* scores) {
    scores->assign(parts.size(), std::vector<double>(1, 0.0));
    return true;
  };
  for (const auto& [typed, value] :
       std::vector<std::pair<std::string, std::string>>{
           {"mailno", "mailの"},
           {"testno", "testの"},
           {"email", "email"},
           {"download", "download"},
           {"deploy", "deploy"}}) {
    const auto answers =
        FindTypoAnswers(table_, typed, Cost(), score, TypoAnswerOptions());
    ASSERT_FALSE(answers.empty()) << typed;
    EXPECT_EQ(answers[0].value, value);
    EXPECT_TRUE(answers[0].sure);
  }
}

TEST_F(TypoAnswerTest, FarKeyOnlyForLeftoverLetters) {
  known_["さいよう"] = {3000, "採用", {4}};
  const auto answers =
      FindTypoAnswers(table_, "saiyop", Cost(), nullptr, TypoAnswerOptions());
  ASSERT_FALSE(answers.empty());
  EXPECT_EQ(answers[0].value, "採用");
  EXPECT_EQ(answers[0].kind, SlipKind::kFar);
  for (const Slip& slip : OneSlipReadings(table_, "saiyou")) {
    EXPECT_NE(slip.kind, SlipKind::kFar);
  }
}

TEST_F(TypoAnswerTest, SlipsInSeveralPlaces) {
  EXPECT_TRUE(LeftoverPlaces(table_, "ekimaedematterune").empty());
  EXPECT_EQ(LeftoverPlaces(table_, "eikmaedematgerune"),
            (std::vector<size_t>{2, 10}));
  known_["えきまえでま"] = {3000, "駅前でま", {5, 1}};
  known_["えきまえでまってるね"] = {6000, "駅前で待ってるね", {5, 5}};
  const auto answers = FindTypoAnswers(table_, "ekmaedemattrune", Cost(),
                                       nullptr, TypoAnswerOptions());
  ASSERT_FALSE(answers.empty());
  EXPECT_EQ(answers[0].value, "駅前で待ってるね");
}

TEST_F(TypoAnswerTest, EnglishLexicon) {
  EXPECT_GT(EnglishLexicon::Size("meeting"), 0);
  EXPECT_EQ(EnglishLexicon::Size("kitsune"), 0);
  EXPECT_EQ(EnglishLexicon::Size("meetin"), 0);
  EXPECT_EQ(EnglishLexicon::Written("youtube"), "YouTube");
  EXPECT_EQ(EnglishLexicon::Written("yes"), "yes");
  EXPECT_EQ(EnglishLexicon::Written("qwxz"), "qwxz");
  EXPECT_LT(EnglishLexicon::SpellingCost("shopping"),
            EnglishLexicon::SpellingCost("pxqzvkgg"));
}

TEST_F(TypoAnswerTest, Memo) {
  TypoAnswer answer;
  answer.value = "べき";
  LastTypoAnswers::Set("baki", {answer});
  EXPECT_EQ(LastTypoAnswers::Get("baki").size(), 1);
  EXPECT_TRUE(LastTypoAnswers::Get("beki").empty());
  EXPECT_TRUE(LastTypoAnswers::Get("").empty());
}

}  // namespace
}  // namespace mozc::prediction
