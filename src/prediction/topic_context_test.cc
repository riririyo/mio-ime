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


#include "prediction/topic_context.h"

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include "absl/strings/string_view.h"
#include "composer/composer.h"
#include "prediction/recent_typed_text.h"
#include "prediction/topic_clusters.h"
#include "prediction/topic_memory.h"
#include "protocol/commands.pb.h"
#include "protocol/config.pb.h"
#include "request/conversion_request.h"
#include "testing/gunit.h"

namespace mozc::prediction {
namespace {

constexpr int64_t kMinute = 60 * 1000;
constexpr int64_t kNow = 1800000000000;

TopicContext::Evidence FromField(absl::string_view field) {
  TopicContext::Sources sources;
  sources.field_text = field;
  return TopicContext::Build(sources);
}

TopicContext::Evidence FromHistory(const RecentTypedText& text,
                                   absl::string_view app) {
  TopicContext::Sources sources;
  sources.history = text.WeightedWords(kNow, app, 64);
  return TopicContext::Build(sources);
}

// The homophone the evidence prefers among `values` (equal dictionary cost),
// or "" when none gets a bonus.
std::string Winner(const TopicContext::Evidence& evidence,
                   const std::vector<std::string>& values) {
  std::string best;
  int best_bonus = 0;
  for (const std::string& v : values) {
    const int bonus = TopicContext::Bonus(v, evidence);
    if (bonus > best_bonus) {
      best_bonus = bonus;
      best = v;
    }
  }
  return best;
}

const std::vector<std::string> kKouen = {"公園", "公演", "講演", "後援"};
const std::vector<std::string> kKikai = {"機械", "機会", "器械"};
const std::vector<std::string> kKinou = {"機能", "昨日", "帰納"};

TEST(TopicContextTest, FieldTextPointsAtTheRightHomophone) {
  // 公園 is the dictionary's first choice anyway; 散歩 alone (one word of
  // its cluster) gives no bonus, 散歩 and 公園 together do.
  EXPECT_EQ(Winner(FromField("犬と散歩してきた。"), kKouen), "");
  EXPECT_EQ(Winner(FromField("犬と公園を散歩してきた。"), kKouen), "公園");
  EXPECT_EQ(Winner(FromField("公園の遊具で遊んだ。"), kKouen), "公園");
  EXPECT_EQ(Winner(FromField("昨日のライブ最高だった。チケット取れてよかった。"),
                   kKouen),
            "公演");
  EXPECT_EQ(Winner(FromField("来週のセミナーの講師が決まりました。"), kKouen),
            "講演");
  EXPECT_EQ(Winner(FromField("工場で製造ラインを見学した。"), kKikai), "機械");
  EXPECT_EQ(Winner(FromField("会議で話せるチャンスがあった。"), kKikai), "機会");
  // 設定画面 is not in the table; 設定 and 画面 are found in it.
  EXPECT_EQ(Winner(FromField("設定画面のオプションを開いた。"), kKinou), "機能");
}

TEST(TopicContextTest, NeutralTextGivesNoBonus) {
  for (const absl::string_view field :
       {"よろしくお願いします。", "ありがとう、またね。", "いい天気ですね。",
        "明日の朝、駅で待ち合わせよう。"}) {
    const TopicContext::Evidence evidence = FromField(field);
    for (const auto* values : {&kKouen, &kKikai, &kKinou}) {
      for (const std::string& v : *values) {
        EXPECT_EQ(TopicContext::Bonus(v, evidence), 0) << field << " " << v;
      }
    }
  }
}

TEST(TopicContextTest, OneWeakWordIsNotEnough) {
  // A single clue word counts less than a clear topic: チケット alone (0.7) or
  // 音楽 alone (0.6) does not decide 公演.
  EXPECT_EQ(TopicContext::Bonus("公演", FromField("チケット")), 0);
  EXPECT_EQ(TopicContext::Bonus("公演", FromField("音楽")), 0);
  EXPECT_GT(TopicContext::Bonus("公演", FromField("音楽とチケット")), 0);
  // The same coarse topic only (天気 and 公園) is not enough either.
  EXPECT_EQ(TopicContext::Bonus("公園", FromField("天気")), 0);
}

// Ordinary text before the cursor that is about something else must not
// swap a homophone: one word of a cluster, shared kanji or the same coarse
// topic are not enough, and names say who, not what about.
TEST(TopicContextTest, UnrelatedTextDoesNotSwap) {
  const TopicContext::Evidence evidence = FromField(
      "柳沢さんは今日お休み。上田さんと話す。千葉さんが来ました。"
      "高木さんに電話した。山本さんはちょっと遅れる。小川さんは出張です。"
      "今週は雨が多い。一日中家にいた。何度も同じことを言う。");
  for (const char* v : {"緒川", "植田", "高城", "山下", "千葉山", "週間",
                        "一寸", "何処", "日日", "感心", "正確", "提示"}) {
    EXPECT_EQ(TopicContext::Bonus(v, evidence), 0) << v;
  }
  // Names before an honorific are not topic words at all.
  for (const char* name : {"柳沢", "上田", "千葉", "高木", "山本", "小川"}) {
    EXPECT_EQ(evidence.words.count(name), 0u) << name;
  }
}

// Words of the cluster alone need three of them; with a clue word two do.
TEST(TopicContextTest, ClusterWordsAloneNeedThree) {
  // 仲間, 友人, 一緒 share the fine cluster of 機会 (none is a clue word).
  const int fine = TopicClusters::Lookup("機会").fine;
  ASSERT_GE(fine, 0);
  for (const char* w : {"仲間", "友人", "一緒"}) {
    ASSERT_EQ(TopicClusters::Lookup(w).fine, fine) << w;
    ASSERT_EQ(TopicContext::ClueWeight("機会", w), 0.0) << w;
  }
  // ...but that cluster is loose (100+ words): not even three of them count.
  EXPECT_GT(TopicClusters::FineSize(fine), TopicContext::kMaxClusterOnlySize);
  EXPECT_EQ(TopicContext::Strength("機会", FromField("仲間と友人")), 0.0);
  EXPECT_EQ(TopicContext::Strength("機会", FromField("仲間と友人と一緒")), 0.0);
  // A tight cluster: three of its words do, two do not.
  const int tight = TopicClusters::Lookup("公園").fine;
  ASSERT_LE(TopicClusters::FineSize(tight), TopicContext::kMaxClusterOnlySize);
  for (const char* w : {"広場", "芝生", "並木"}) {
    ASSERT_EQ(TopicClusters::Lookup(w).fine, tight) << w;
    ASSERT_EQ(TopicContext::ClueWeight("公園", w), 0.0) << w;
  }
  EXPECT_EQ(TopicContext::Strength("公園", FromField("広場と芝生")), 0.0);
  EXPECT_GT(TopicContext::Strength("公園", FromField("広場と芝生と並木")), 0.9);
  // One cluster word and one clue word: enough.
  EXPECT_GT(TopicContext::Strength("機能", FromField("オプションの設定")), 0.9);
}

TEST(TopicContextTest, HiraganaFirstStaysForTheNewRules) {
  EXPECT_TRUE(TopicContext::IsHiraganaOnly("ちょっと"));
  EXPECT_TRUE(TopicContext::IsHiraganaOnly("どこ"));
  EXPECT_FALSE(TopicContext::IsHiraganaOnly("一寸"));
  EXPECT_FALSE(TopicContext::IsHiraganaOnly("ライブ"));
  EXPECT_FALSE(TopicContext::IsHiraganaOnly(""));
  const TopicContext::Evidence evidence =
      FromField("昨日のライブ最高だった。チケット取れてよかった。");
  EXPECT_GT(TopicContext::BonusOver("公演", "公園", evidence), 0);
  EXPECT_EQ(TopicContext::BonusOver("公演", "こうえん", evidence), 0);
}

TEST(TopicContextTest, OtherApplicationsAndOldTextCountLess) {
  RecentTypedText text;
  // One clue word typed a minute ago in another application: too weak.
  text.Replace({{kNow - kMinute, "slack.exe", "ライブ行ってきた"}});
  EXPECT_EQ(TopicContext::Bonus("公演", FromHistory(text, "notepad.exe")), 0);
  // ...but in the same application it decides.
  EXPECT_GT(TopicContext::Bonus("公演", FromHistory(text, "slack.exe")), 0);
  // Two clue words in another application add up.
  text.Replace({{kNow - kMinute, "slack.exe", "ライブのチケット取れた"}});
  EXPECT_GT(TopicContext::Bonus("公演", FromHistory(text, "notepad.exe")), 0);
  // Two hours ago in the same application (within the newest 1000
  // characters): one clue word alone is too weak, a clear topic is not.
  text.Replace({{kNow - 120 * kMinute, "slack.exe", "ライブ"}});
  EXPECT_EQ(TopicContext::Bonus("公演", FromHistory(text, "slack.exe")), 0);
  text.Replace(
      {{kNow - 120 * kMinute, "slack.exe", "武道館のライブ、チケット当たった"}});
  EXPECT_GT(TopicContext::Bonus("公演", FromHistory(text, "slack.exe")), 0);
}

TEST(TopicContextTest, FieldIsStrongerThanHistory) {
  RecentTypedText text;
  text.Replace({{kNow - 10 * kMinute, "a.exe", "散歩"}});
  TopicContext::Sources sources;
  sources.history = text.WeightedWords(kNow, "a.exe", 64);
  sources.field_text = "ライブのチケットが当たった。";
  const TopicContext::Evidence evidence = TopicContext::Build(sources);
  EXPECT_GT(TopicContext::Bonus("公演", evidence),
            TopicContext::Bonus("公園", evidence));
}

TEST(TopicContextTest, OlderTopicMemoryRuleIsKept) {
  // TopicMemory alone: 文章 -> 文量 by the shared kanji, as before.
  TopicContext::Sources sources;
  sources.memory = {{"文章", 1.0}};
  const TopicContext::Evidence evidence = TopicContext::Build(sources);
  EXPECT_GT(TopicContext::Bonus("文量", evidence), 2316);
  EXPECT_EQ(TopicContext::Bonus("分量", evidence), 0);
}

ConversionRequest MakeRequest(const config::Config& config,
                              const commands::Context& context,
                              commands::Context::InputFieldType type =
                                  commands::Context::NORMAL) {
  composer::Composer composer;
  composer.SetInputFieldType(type);
  return ConversionRequestBuilder()
      .SetComposer(composer)
      .SetContext(context)
      .SetConfig(config)
      .SetRequestType(ConversionRequest::CONVERSION)
      .Build();
}

bool IsOnList(absl::string_view app, absl::string_view list) {
  return std::string(list).find(std::string(app)) != std::string::npos;
}

TEST(TopicContextTest, PrivacyRulesStopTheNewContext) {
  config::Config config;
  commands::Context context;
  context.set_application_exe_name("notepad.exe");
  context.set_preceding_text("ライブのチケットが当たった。");
  EXPECT_TRUE(TopicContext::MayUseContext(MakeRequest(config, context)));
  EXPECT_GT(TopicContext::Bonus(
                "公演", TopicContext::ForRequest(MakeRequest(config, context),
                                                 kNow)),
            0);

  // Password, number and phone fields.
  for (const auto type : {commands::Context::PASSWORD,
                          commands::Context::NUMBER, commands::Context::TEL}) {
    const ConversionRequest request = MakeRequest(config, context, type);
    EXPECT_FALSE(TopicContext::MayUseContext(request));
    EXPECT_EQ(TopicContext::Bonus("公演",
                                  TopicContext::ForRequest(request, kNow)),
              0);
  }
  // Private input.
  {
    commands::Context priv = context;
    priv.set_is_private_input(true);
    EXPECT_FALSE(TopicContext::MayUseContext(MakeRequest(config, priv)));
  }
  // Incognito, no history, sakiyomi off, 標準変換.
  {
    config::Config c = config;
    c.set_incognito_mode(true);
    EXPECT_FALSE(TopicContext::MayUseContext(MakeRequest(c, context)));
  }
  {
    config::Config c = config;
    c.set_history_learning_level(config::Config::NO_HISTORY);
    EXPECT_FALSE(TopicContext::MayUseContext(MakeRequest(c, context)));
  }
  {
    config::Config c = config;
    c.set_run_with_you_continuation(false);
    EXPECT_FALSE(TopicContext::MayUseContext(MakeRequest(c, context)));
  }
  {
    config::Config c = config;
    c.set_run_with_you_plain_mode(true);
    EXPECT_FALSE(TopicContext::MayUseContext(MakeRequest(c, context)));
  }
  // An application on モジレコ's exclusion list.
  RecentTypedText& global = RecentTypedText::Global();
  global.ClearForTest();
  global.Replace({{kNow - kMinute, "notepad.exe", "工場の機械"}});
  global.SetExcludedApps("keepass.exe", &IsOnList);
  {
    commands::Context excluded = context;
    excluded.set_application_exe_name("KeePass.exe");
    const ConversionRequest request = MakeRequest(config, excluded);
    EXPECT_FALSE(TopicContext::MayUseContext(request));
    EXPECT_EQ(TopicContext::Bonus("公演",
                                  TopicContext::ForRequest(request, kNow)),
              0);
    EXPECT_EQ(TopicContext::Bonus("機械",
                                  TopicContext::ForRequest(request, kNow)),
              0);
  }
  global.ClearForTest();
}

TEST(TopicContextTest, ModjirecoOffUsesOnlyFieldAndMemory) {
  RecentTypedText& global = RecentTypedText::Global();
  global.ClearForTest();
  TopicMemory::Global().Clear();
  config::Config config;
  commands::Context context;
  context.set_application_exe_name("notepad.exe");
  // Off: the history copy is empty; the field still counts.
  context.set_preceding_text("工場の製造ラインで");
  EXPECT_GT(TopicContext::Bonus(
                "機械", TopicContext::ForRequest(MakeRequest(config, context),
                                                 kNow)),
            0);
  context.clear_preceding_text();
  EXPECT_EQ(TopicContext::Bonus(
                "機械", TopicContext::ForRequest(MakeRequest(config, context),
                                                 kNow)),
            0);
  // On: what モジレコ kept counts too.
  global.Replace({{kNow - 3 * kMinute, "notepad.exe", "工場の製造ライン"}});
  EXPECT_GT(TopicContext::Bonus(
                "機械", TopicContext::ForRequest(MakeRequest(config, context),
                                                 kNow)),
            0);
  global.Disable();
  EXPECT_EQ(TopicContext::Bonus(
                "機械", TopicContext::ForRequest(MakeRequest(config, context),
                                                 kNow)),
            0);
  global.ClearForTest();
}


// Cost per conversion request with a full history (400 pieces, 4000
// characters) and a 300-character field: build the evidence once, then score
// 20 candidates. Printed as RWY_BENCH for the CI log.
TEST(TopicContextTest, CostWithAFullHistory) {
  RecentTypedText text;
  std::vector<RecentTypedText::Piece> pieces;
  const char* kLines[] = {"工場の製造ラインで部品を交換した",
                          "来週のセミナーの講師が決まりました",
                          "設定画面のオプションを見直した",
                          "犬と公園を散歩してきた"};
  for (int i = 0; i < 400; ++i) {
    pieces.push_back({kNow - i * 20 * 1000, i % 3 == 0 ? "slack.exe" : "notepad.exe",
                      kLines[i % 4]});
  }
  text.Replace(pieces);
  std::string field;
  while (field.size() < 900) field += "昨日のライブ最高だった。チケット取れてよかった。";
  const std::vector<std::string> values = {
      "公園", "公演", "講演", "後援", "機械", "機会", "器械", "機能", "昨日",
      "帰納", "今日", "明日", "会議", "設定", "画面", "音楽", "工場", "部品",
      "講師", "散歩"};
  constexpr int kRounds = 200;
  int sink = 0;
  const auto t0 = std::chrono::steady_clock::now();
  for (int r = 0; r < kRounds; ++r) {
    TopicContext::Sources sources;
    sources.field_text = field;
    sources.history = text.WeightedWords(kNow, "notepad.exe", 64);
    const TopicContext::Evidence evidence = TopicContext::Build(sources);
    for (const std::string& v : values) sink += TopicContext::Bonus(v, evidence);
  }
  const double us = std::chrono::duration<double, std::micro>(
                        std::chrono::steady_clock::now() - t0)
                        .count() /
                    kRounds;
  std::printf("RWY_BENCH topic_context_request avg_us=%.1f (sink %d)\n", us,
              sink);
  EXPECT_GT(sink, 0);
  // A conversion request must stay far below a keystroke's budget.
  EXPECT_LT(us, 20000.0);
}

}  // namespace
}  // namespace mozc::prediction
