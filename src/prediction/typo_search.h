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

// mio: finds a one-slip correction of what was typed, with the converter's
// own dictionary instead of a hand-made word list.
//
// The typed romaji is changed in one place at a time the way fingers slip
// (two keys swapped, a key left out, a key too many, a neighbouring key, a
// wrong vowel). Every changed reading that is still clean kana is converted,
// and the conversion cost (dictionary word costs + connection costs, the same
// numbers that choose the first candidate) is compared with the cost of what
// was typed. Only a change that makes the sentence much more likely, by more
// than what the slip itself costs, is an answer.
//
// Pure logic: the conversion is a function given by the caller.

#ifndef MOZC_PREDICTION_TYPO_SEARCH_H_
#define MOZC_PREDICTION_TYPO_SEARCH_H_

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "absl/strings/string_view.h"
#include "composer/table.h"

namespace mozc::prediction {

struct TypoPath {
  int cost = 0;
  std::string value;
  // Kana lengths (characters) of the phrases of the path; may be empty.
  std::vector<int> phrases;
};
// The cheapest conversion of a reading, or nullopt.
using TypoCostFn =
    std::function<std::optional<TypoPath>(absl::string_view kana)>;

// No slips: kEnglish, (a part of) the letters is an English word; kJapanese,
// the letters typed in the alphanumeric mode are Japanese.
enum class SlipKind {
  kSwap,
  kExtra,
  kMissing,
  kNear,
  kVowel,
  kDouble,
  kFar,
  kSeveral,
  kEnglish,
  kJapanese
};
const char* SlipKindName(SlipKind kind);

struct Slip {
  std::string raw;   // the corrected romaji
  std::string kana;  // its reading
  SlipKind kind = SlipKind::kSwap;
  int penalty = 0;  // how unlikely the slip is, in conversion cost
};

struct TypoFound {
  Slip slip;
  std::string value;
  int cost = 0;
  // typed cost - (cost + penalty). Larger is surer.
  int gain = 0;
  // Letters read one by one (USBを: ゆーえすびーを), for asking the model how
  // usual they are; empty for words, and for slips. `spoken_gain` goes with it.
  std::string spoken;
  int spoken_gain = 0;
  // No known word: only good when the model says so.
  bool spoken_only = false;
};

struct TypoSearchResult {
  bool typed_has_leftover = false;
  int typed_cost = 0;
  std::string typed_kana;
  int conversions = 0;
  int kana_converted = 0;
  // By gain, the best first.
  std::vector<TypoFound> found;
};

// The reading of lower case romaji, or "" when letters are left over (a last
// n is ん).
std::string RomajiReading(const composer::Table& table, absl::string_view raw);

// Where letters are left over: the first letter of each place that is no kana.
std::vector<size_t> LeftoverPlaces(const composer::Table& table,
                                   absl::string_view raw);

// How unlikely a run of kana is, in conversion cost (from a kana trigram table
// made from the dictionary itself, see tools/typo).
int KanaCost(absl::string_view kana);

// Every reading one slip away from `raw`, each once, with its cheapest slip.
// A key far away from the right one (kFar) only when letters are left over,
// and not in very short ones.
std::vector<Slip> OneSlipReadings(const composer::Table& table,
                                  absl::string_view raw);

// The cost of lower case letters as an English word, or 0. `whole` is true for
// everything that was typed, false for a part of it.
using EnglishCostFn = std::function<int(absl::string_view word, bool whole)>;

struct TypoSearchOptions {
  // No English when it is not set.
  EnglishCostFn english;
  // How a word is written (youtube -> YouTube); as typed when it is not set.
  std::function<std::string(absl::string_view word)> written;
  // An English word with one slip in it (desgin): the cost besides the word
  // and the slip.
  int english_slip = 1500;
  // How much likelier English is when the letters are no clean kana.
  int leftover_bonus = 3000;
  // ... and when they are only three or four: few slips fit in them, and CPU
  // is typed more often than a slip of こう that looks like it.
  int short_english_bonus = 2500;
  // The cost of two to four consonants before a particle that are no known word
  // (pcを, dvdが): an abbreviation. Only with letters left over; 0 = no.
  int abbreviation = 0;
  // The same for any two to four letters when the model is asked about them
  // (TypoFound::spoken): the word is as likely as its reading. 0 = no.
  int spoken = 0;
  size_t max_results = 1;
  // Only changes with at least this gain are looked for.
  int min_gain = 0;
  // ... and with this when what was typed costs at least so much per character:
  // it hardly reads as Japanese, as このひん for このほん. 0 = no difference.
  int doubtful_cost = 0;
  int doubtful_min_gain = 0;
  // Changes that are converted at all: the most likely ones as kana.
  size_t max_window = 32;
  // Changes converted as a whole sentence at the end.
  size_t max_verify = 6;
  // For measuring: convert the whole sentence for every change.
  bool exhaustive = false;
};

TypoSearchResult SearchTypos(const composer::Table& table,
                             absl::string_view raw, const TypoCostFn& cost,
                             const TypoSearchOptions& options);

}  // namespace mozc::prediction

#endif  // MOZC_PREDICTION_TYPO_SEARCH_H_
