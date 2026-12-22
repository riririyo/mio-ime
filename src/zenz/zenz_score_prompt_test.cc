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

#include "zenz/zenz_score_prompt.h"

#include <string>
#include <vector>

#include "testing/gunit.h"

namespace mozc::zenz {
namespace {

TEST(ZenzScorePromptTest, RoundTrip) {
  const std::vector<ZenzScoreItem> items = {{"", "イロンナ"}, {"イ", "ラー"}};
  const std::string prompt = BuildZenzScorePrompt(items);
  EXPECT_TRUE(IsZenzScorePrompt(prompt));
  std::vector<ZenzScoreItem> parsed;
  ASSERT_TRUE(ParseZenzScorePrompt(prompt, &parsed));
  ASSERT_EQ(parsed.size(), 2);
  EXPECT_EQ(parsed[0].rest, "イロンナ");
  EXPECT_EQ(parsed[1].prefix, "イ");
}

TEST(ZenzScorePromptTest, OnlyKatakana) {
  EXPECT_EQ(BuildZenzScorePrompt({{"", ""}}), "");
  EXPECT_EQ(BuildZenzScorePrompt({{"", "いろ"}}), "");
  EXPECT_EQ(BuildZenzScorePrompt({{"", "イ\""}}), "");
  EXPECT_EQ(BuildZenzScorePrompt({{"\\\"}", "イ"}}), "");
  EXPECT_FALSE(IsZenzScorePrompt("\xEE\xB8\x82" "abc"));
  std::vector<ZenzScoreItem> parsed;
  EXPECT_FALSE(ParseZenzScorePrompt("\xEE\xB8\x8F" "abc", &parsed));
  EXPECT_FALSE(ParseZenzScorePrompt("\xEE\xB8\x8F\tabc", &parsed));
}

TEST(ZenzScorePromptTest, Json) {
  const ZenzScoreItem item = {"ア", "イロ"};
  EXPECT_EQ(BuildZenzScoreJsonBody(item),
            "{\"prompt\":\"\\uee00ア\",\"n_predict\":2,\"temperature\":0.0,"
            "\"n_probs\":1,\"post_sampling_probs\":false,\"stream\":false,"
            "\"cache_prompt\":true,\"grammar\":\"root ::= \\\"イロ\\\"\"}");
  EXPECT_EQ(
      ZenzScoreLineFromJson(
          R"({"content":"イロ","completion_probabilities":[)"
          R"({"id":1,"token":"イ","bytes":[1,2],"logprob":-1.25,)"
          R"("top_logprobs":[{"id":2,"token":"ア","bytes":[3],"logprob":-0.1}]},)"
          R"({"id":1,"token":"ロ","bytes":[1,2],"logprob":-99.5,)"
          R"("top_logprobs":[{"id":2,"token":"ア","bytes":[3],"logprob":-0.2}]}]})",
          item),
      "-1.250 -15.000");
  EXPECT_EQ(ZenzScoreLineFromJson(R"({"content":"イロ"})", item), "");
}

TEST(ZenzScorePromptTest, Scores) {
  const std::vector<ZenzScoreItem> items = {{"", "イロ"}, {"イ", "ラ"}};
  std::vector<std::vector<double>> scores;
  ASSERT_TRUE(ParseZenzScores("-1.5 -2\n-3", items, &scores));
  EXPECT_EQ(scores[0], (std::vector<double>{-1.5, -2}));
  EXPECT_EQ(scores[1], (std::vector<double>{-3}));
  EXPECT_FALSE(ParseZenzScores("色", items, &scores));
  EXPECT_FALSE(ParseZenzScores("-1.5 -2", items, &scores));
  EXPECT_FALSE(ParseZenzScores("-1.5 -2\n-3 -4", items, &scores));
  const std::vector<ZenzScoreItem> three = {{"", "イ"}, {"", "ロ"}, {"", "ハ"}};
  ASSERT_TRUE(ParseZenzScores("-1\n-2", three, &scores));  // out of time
  EXPECT_EQ(scores.size(), 2);
  EXPECT_FALSE(ParseZenzScores("-1", three, &scores));
}

}  // namespace
}  // namespace mozc::zenz
