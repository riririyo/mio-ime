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


// sakiyomi: what the user is writing about, for homophone choice
// (こうえん: 公園 after a walk, 公演 after a concert, 講演 after a seminar).
//
// Evidence comes from three places, strongest first:
//   1. the text before the cursor in the field (the newest 100 characters
//      count fully, the 300 before them 0.8);
//   2. what モジレコ kept (RecentTypedText: the last 30 minutes and the
//      newest 1000 characters, same application heavier than others);
//   3. the short-term TopicMemory (commits of the last 30 minutes, RAM).
// When モジレコ is off only 1 and 3 are used.
//
// A homophone gets a cost bonus only when the evidence clearly points at it:
// words of its own topic cluster, a hand-written clue (ライブ -> 公演), or
// (weaker) a shared kanji. The bonus of the older TopicMemory-only rule is
// kept as it was, so this only ever adds evidence.

#ifndef MOZC_PREDICTION_TOPIC_CONTEXT_H_
#define MOZC_PREDICTION_TOPIC_CONTEXT_H_

#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "absl/strings/string_view.h"
#include "prediction/topic_clusters.h"
#include "request/conversion_request.h"

namespace mozc::prediction {

class TopicContext {
 public:
  using Words = std::vector<std::pair<std::string, double>>;

  struct Sources {
    absl::string_view field_text;  // text before the cursor
    Words history;                 // RecentTypedText::WeightedWords
    Words memory;                  // TopicMemory::Topics
  };

  struct Evidence {
    TopicEvidence legacy;  // TopicMemory only (the rule before)
    TopicEvidence all;     // every source
    std::unordered_map<int, int> fine_words;  // distinct words per cluster
    std::unordered_map<std::string, double> words;  // every source
    bool empty() const { return legacy.empty() && all.empty(); }
  };

  // Field text: the newest kFieldNearChars characters weigh
  // kFieldNearWeight, the kFieldFarChars before them kFieldFarWeight.
  static constexpr size_t kFieldNearChars = 100;
  static constexpr size_t kFieldFarChars = 300;
  static constexpr double kFieldNearWeight = 1.0;
  static constexpr double kFieldFarWeight = 0.8;

  // Strength of the evidence for a homophone: the weights of the words of
  // its fine topic cluster plus the clue words (kClues) times their weight.
  // It counts only when at least kMinSupport distinct words back it (at
  // least one of them a clue word; kMinClusterOnlySupport words of the
  // cluster without a clue), or one clue word alone reaches kMinStrength: one word of the same cluster in an
  // unrelated sentence must not swap a homophone. Shared kanji and the coarse
  // cluster are left to the older topic-memory rule (they swapped too much in
  // long unrelated text). At kMinStrength or more the homophone gets
  // kBonusPerStrength per unit (at most kMaxBonus) off its cost.
  static constexpr int kMinSupport = 2;
  // Without any clue word, words of the cluster alone need this many, and
  // only in a cluster of at most kMaxClusterOnlySize words (the median
  // cluster has about 40; loose ones with 100+ say little).
  static constexpr int kMinClusterOnlySupport = 3;
  static constexpr size_t kMaxClusterOnlySize = 100;
  static constexpr double kMinStrength = 0.9;
  static constexpr int kBonusPerStrength = 3000;
  static constexpr int kMaxBonus = 4500;

  // Words of every source, each with its strongest weight. A long kanji run
  // that is not a known word ("設定画面") also gives the known words in it
  // ("設定", "画面"). Names before さん / くん / ちゃん / 様 are left out
  // of the field text (RecentTypedText::TopicWords).
  static Words MergeWords(const Sources& sources);
  static Evidence Build(const Sources& sources);

  // Clue weight of `clue` for `target` (0 when none).
  static double ClueWeight(absl::string_view target, absl::string_view clue);
  // Strength (see above) for the content word `value`.
  static double Strength(absl::string_view value, const Evidence& evidence);
  // Cost bonus (>= 0) for the content word `value`: the larger of the older
  // TopicMemory rule and the new one.
  static int Bonus(absl::string_view value, const Evidence& evidence,
                   absl::string_view top = "", int top_cost = 0);
  // The bonus for `value` when `top` is shown first now: none when `top` is
  // hiragana only (ちょっと, まだ; 一寸 and 未だ are no topic).
  // `top_cost`: its word cost (0 = unknown), see TopicClusters::Bonus.
  static int BonusOver(absl::string_view value, absl::string_view top,
                       const Evidence& evidence, int top_cost = 0);
  static bool IsHiraganaOnly(absl::string_view text);

  // Whether the field text and モジレコ's text may be used for `request`.
  // No in password / number / phone / non-prose / private fields, incognito,
  // no-history mode, with sakiyomi off or in 標準変換 (plain mode), in an
  // application whose sakiyomi features are off, and in an application on
  // モジレコ's exclusion list.
  static bool MayUseContext(const ConversionRequest& request);
  // The evidence for `request` at `now_ms`. Without MayUseContext only the
  // TopicMemory part (as before).
  static Evidence ForRequest(const ConversionRequest& request, int64_t now_ms);
  // Evaluation only (sakiyomi_eval --topic_context=false): ForRequest gives
  // only the older topic-memory rule, as before this change.
  static void SetNewRulesEnabledForEval(bool enabled);
  static bool NewRulesEnabled();
  // The longer of preceding_text and zenz_preceding_text.
  static absl::string_view FieldTextOf(const ConversionRequest& request);
};

}  // namespace mozc::prediction

#endif  // MOZC_PREDICTION_TOPIC_CONTEXT_H_
