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

// mio: what the first Space offers as 「もしかして」. The typing search
// (typo_search.h) proposes changes by the dictionary; the reading model of
// Zenz, when it is running, says which reading people really write. The two
// are added up as probabilities.

#ifndef MOZC_PREDICTION_TYPO_ANSWER_H_
#define MOZC_PREDICTION_TYPO_ANSWER_H_

#include <functional>
#include <string>
#include <vector>

#include "absl/strings/string_view.h"
#include "composer/table.h"
#include "prediction/typo_search.h"

namespace mozc::prediction {

// `rest` after `prefix`, both hiragana.
struct ReadingPart {
  std::string prefix;
  std::string rest;
};
// The log probability of every character of every `rest`. False: no answer (in
// time).
using ReadingScoreFn =
    std::function<bool(const std::vector<ReadingPart>& parts,
                       std::vector<std::vector<double>>* scores)>;

struct TypoAnswer {
  std::string value;  // what is shown
  std::string raw;    // the corrected romaji (what was typed for English)
  std::string kana;   // its reading, empty for English
  SlipKind kind = SlipKind::kSwap;
  int score = 0;
  // Sure enough to come before the ordinary conversion.
  bool sure = false;
};

struct TypoAnswerOptions {
  size_t max_results = 3;
  // Letters typed at most (longer text is left alone).
  size_t max_raw = 90;
  // Slips in one text at most.
  int max_slips = 3;
  bool english = true;
};

// The corrections of lower case romaji, the best first. `score` may be null.
std::vector<TypoAnswer> FindTypoAnswers(const composer::Table& table,
                                   absl::string_view raw,
                                   const TypoCostFn& cost,
                                   const ReadingScoreFn& score,
                                   const TypoAnswerOptions& options);

// The answers for what was typed last, for the candidate list (the search
// itself runs once, at Space). RAM only. Thread safe.
class LastTypoAnswers {
 public:
  static void Set(absl::string_view raw, std::vector<TypoAnswer> answers);
  static std::vector<TypoAnswer> Get(absl::string_view raw);
};

}  // namespace mozc::prediction

#endif  // MOZC_PREDICTION_TYPO_ANSWER_H_
