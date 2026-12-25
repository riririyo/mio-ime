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

#include <algorithm>
#include <cstddef>
#include <mutex>  // NOLINT
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "absl/strings/ascii.h"
#include "absl/strings/match.h"
#include "absl/strings/string_view.h"
#include "composer/table.h"
#include "prediction/english_words.h"
#include "prediction/typo_search.h"

namespace mozc::prediction {
namespace {

// Measured with src/evaluation/sakiyomi (see SAKIYOMI.md): 2,000 sentences
// typed correctly and 3,800 with one slip.
//
// With the reading model: gain + kCostPerNat * (its log probability of the
// new reading - of the typed one).
constexpr int kCostPerNat = 500;
// Below this the model is not asked, since Space waits for each question. With
// -1500 it is asked for 20% of the sentences that are typed correctly, with -500
// for 5%; only slips in short, odd readings need the first (このひん, たんいを
// おおとしそう), and those cost much per character: 9%.
constexpr int kScoredMinGain = -500;
constexpr int kDoubtfulCost = 1440;
constexpr int kDoubtfulMinGain = -1500;
constexpr int kScoredSure = 3500;
constexpr int kScoredMaybe = 1500;
// Without it: the gain alone.
constexpr int kSure = 2000;
constexpr int kMaybe = 300;
// English against a clean reading: a Japanese reading costs the model about
// this much; when the typed one costs more, English becomes likelier.
constexpr double kUsualNatsPerChar = 3.0;
constexpr double kUsualNatsStart = 3.0;
// Readings the model is asked about.
constexpr size_t kMaxScored = 2;
// Characters after a change that still tell something about it.
constexpr size_t kAfterChange = 4;
// Added to the cost of letters that only look like English.
constexpr int kUnknownEnglish = 6000;
constexpr int kNoVowels = 6000;
// An abbreviation whose reading the model is asked about.
constexpr int kSpoken = 3000;
constexpr size_t kSurelyEnglishLetters = 4;
// What EnglishLexicon::WordCost gives the most common words (zoom, not teat).
constexpr int kEverydayEnglish = 8500;
// ... and, from one letter more, names that are well known (Chrome).
constexpr int kKnownEnglish = 10500;

// Kana are 3 bytes each.
size_t Chars(absl::string_view kana) { return kana.size() / 3; }
std::string Cut(absl::string_view kana, size_t begin, size_t end) {
  return std::string(kana.substr(begin * 3, (end - begin) * 3));
}

struct Change {
  size_t begin = 0;      // first character that differs
  size_t typed_end = 0;  // the end of the compared part in the typed reading
  size_t new_end = 0;    // ... and in the new one
};

Change Compare(absl::string_view typed, absl::string_view kana) {
  const size_t n = Chars(typed), m = Chars(kana);
  const size_t common = std::min(n, m);
  Change c;
  while (c.begin < common &&
         typed.substr(c.begin * 3, 3) == kana.substr(c.begin * 3, 3)) {
    ++c.begin;
  }
  size_t tail = 0;
  while (tail < common - c.begin && typed.substr((n - 1 - tail) * 3, 3) ==
                                        kana.substr((m - 1 - tail) * 3, 3)) {
    ++tail;
  }
  const size_t after = std::min(tail, kAfterChange);
  c.typed_end = n - tail + after;
  c.new_end = m - tail + after;
  return c;
}

double Sum(const std::vector<double>& values, size_t begin, size_t end) {
  double sum = 0;
  for (size_t i = begin; i < end && i < values.size(); ++i) sum += values[i];
  return sum;
}

// The same when letters are left over in what was typed: the changes are only
// compared with each other and with English words.
bool AddScoresOfLeftover(absl::string_view raw, const ReadingScoreFn& score,
                         std::vector<TypoFound>* found) {
  if (!score) return false;
  std::vector<size_t> index;
  for (size_t i = 0; i < found->size(); ++i) {
    if ((*found)[i].slip.kind != SlipKind::kEnglish) index.push_back(i);
  }
  if (index.empty() || found->size() < 2) return false;
  // An abbreviation is asked about too, by its reading.
  const size_t letters =
      std::find_if(found->begin(), found->end(),
                   [](const TypoFound& f) { return !f.spoken.empty(); }) -
      found->begin();
  if (letters < found->size()) {
    if (index.size() > kMaxScored) index.resize(kMaxScored);
    index.push_back(letters);
  }
  const auto reading = [&](size_t i) -> const std::string& {
    return i == letters ? (*found)[i].spoken : (*found)[i].slip.kana;
  };
  const std::string& one = reading(index[0]);
  size_t head = Chars(one), tail = Chars(one);
  for (const size_t i : index) {
    const std::string& other = reading(i);
    const size_t common = std::min(Chars(one), Chars(other));
    size_t k = 0;
    while (k < common && one.compare(k * 3, 3, other, k * 3, 3) == 0) ++k;
    head = std::min(head, k);
    size_t t = 0;
    while (t < common - head &&
           one.compare(one.size() - (t + 1) * 3, 3, other,
                       other.size() - (t + 1) * 3, 3) == 0) {
      ++t;
    }
    tail = std::min(tail, t);
  }
  if (index.size() == 1) head = tail = 0;
  const size_t cut = tail > kAfterChange ? tail - kAfterChange : 0;
  std::vector<ReadingPart> parts;
  for (const size_t i : index) {
    const std::string& kana = reading(i);
    const size_t end = Chars(kana) - cut;
    if (end <= head) return false;
    parts.push_back({Cut(kana, 0, head), Cut(kana, head, end)});
  }
  std::vector<std::vector<double>> scores;
  if (!score(parts, &scores) || scores.size() != parts.size()) return false;
  std::optional<int> spoken_gain;
  for (size_t k = 0; k < index.size(); ++k) {
    const int added = static_cast<int>(
        kCostPerNat * Sum(scores[k], 0, scores[k].size()));
    if (index[k] == letters) {
      spoken_gain = (*found)[letters].spoken_gain + added;
    } else {
      (*found)[index[k]].gain += added;
    }
  }
  // A Japanese reading of the same letters would cost the model this much
  // (two letters a kana).
  const double usual =
      kUsualNatsStart + kUsualNatsPerChar *
                            std::max(1.0, raw.size() / 2.0 - head - cut);
  for (TypoFound& f : *found) {
    if (f.slip.kind == SlipKind::kEnglish) {
      f.gain -= static_cast<int>(kCostPerNat * usual);
    }
  }
  if (spoken_gain.has_value()) {
    TypoFound& f = (*found)[letters];
    f.gain = std::max(f.gain, *spoken_gain);
  }
  return true;
}

// Adds what the model says to the gains. False when it gave no answer.
bool AddScores(const std::string& typed, const ReadingScoreFn& score,
               std::vector<TypoFound>* found) {
  if (!score) return false;
  std::vector<size_t> index;
  std::vector<Change> changes;
  size_t first = Chars(typed), last = 0;
  const bool english =
      std::any_of(found->begin(), found->end(), [](const TypoFound& one) {
        return one.slip.kind == SlipKind::kEnglish;
      });
  for (size_t i = 0; i < found->size() && index.size() < kMaxScored; ++i) {
    if ((*found)[i].slip.kind == SlipKind::kEnglish) continue;
    index.push_back(i);
    changes.push_back(Compare(typed, (*found)[i].slip.kana));
    first = std::min(first, changes.back().begin);
    last = std::max(last, changes.back().typed_end);
  }
  if (english) {
    first = 0;
    last = Chars(typed);
  }
  if (index.empty() && !english) return true;
  std::vector<ReadingPart> parts;
  if (first < last) {
    parts.push_back({Cut(typed, 0, first), Cut(typed, first, last)});
  }
  const size_t offset = parts.size();
  for (size_t k = 0; k < index.size(); ++k) {
    const std::string& kana = (*found)[index[k]].slip.kana;
    const Change& c = changes[k];
    if (c.new_end <= c.begin) return false;
    parts.push_back(
        {Cut(kana, 0, c.begin), Cut(kana, c.begin, c.new_end)});
  }
  std::vector<std::vector<double>> scores;
  // The answer may stop after the first change (no time left).
  if (!score(parts, &scores) || scores.size() < offset + !index.empty()) {
    return false;
  }
  std::vector<TypoFound> kept;
  for (size_t k = 0; k < index.size() && offset + k < scores.size(); ++k) {
    TypoFound one = std::move((*found)[index[k]]);
    const Change& c = changes[k];
    const std::vector<double>& after = scores[offset + k];
    double delta = Sum(after, 0, after.size());
    if (offset > 0) {
      delta -= Sum(scores[0], c.begin - first, c.typed_end - first);
    }
    one.gain += static_cast<int>(kCostPerNat * delta);
    kept.push_back(std::move(one));
  }
  for (TypoFound& one : *found) {
    if (one.slip.kind != SlipKind::kEnglish) continue;
    const double usual = kUsualNatsStart + kUsualNatsPerChar * scores[0].size();
    const double typed_cost = -Sum(scores[0], 0, scores[0].size());
    one.gain +=
        static_cast<int>(kCostPerNat * std::max(0.0, typed_cost - usual));
    kept.push_back(std::move(one));
  }
  *found = std::move(kept);
  return true;
}

// Whether some letters in `value` are an everyday word this long.
bool HasEverydayEnglish(absl::string_view value, size_t letters) {
  const auto is_letter = [](char c) { return absl::ascii_isalpha(c); };
  for (size_t begin = 0; begin < value.size();) {
    size_t end = begin;
    while (end < value.size() && is_letter(value[end])) ++end;
    if (end - begin >= letters) {
      const absl::string_view word = value.substr(begin, end - begin);
      const int cost = EnglishLexicon::WordCost(absl::AsciiStrToLower(word));
      const bool is_name =
          word.size() > letters && word != absl::AsciiStrToLower(word);
      if (cost > 0 && cost <= (is_name ? kKnownEnglish : kEverydayEnglish)) {
        return true;
      }
    }
    begin = end + 1;
  }
  return false;
}

// Slips in several places that all leave letters over: no single change makes
// clean kana. They are taken from the left, one part of the text at a time.
std::optional<TypoFound> SearchSeveral(const composer::Table& table,
                                       absl::string_view raw,
                                       const TypoCostFn& cost,
                                       const ReadingScoreFn& score,
                                       int max_slips) {
  TypoSearchOptions search;
  search.max_results = kMaxScored;
  std::string text(raw);
  int penalty = 0;
  for (int slips = 0; slips < max_slips; ++slips) {
    const std::vector<size_t> places = LeftoverPlaces(table, text);
    if (places.empty()) break;
    // The part ends after the last vowel before the next place.
    size_t end = text.size();
    for (const size_t place : places) {
      const size_t vowel = text.substr(0, place).find_last_of("aiueo");
      if (vowel != std::string::npos && vowel > places.front()) {
        end = vowel + 1;
        break;
      }
    }
    const std::string part = text.substr(0, end);
    std::vector<TypoFound> found = SearchTypos(table, part, cost, search).found;
    if (found.empty()) return std::nullopt;
    if (end == text.size() && AddScoresOfLeftover(part, score, &found)) {
      std::stable_sort(found.begin(), found.end(),
                       [](const TypoFound& x, const TypoFound& y) {
                         return x.gain > y.gain;
                       });
    }
    penalty += found.front().slip.penalty;
    text = found.front().slip.raw + text.substr(end);
  }
  TypoFound all;
  all.slip.kana = RomajiReading(table, text);
  if (all.slip.kana.empty()) return std::nullopt;
  std::optional<TypoPath> path = cost(all.slip.kana);
  if (!path.has_value()) return std::nullopt;
  all.slip.raw = std::move(text);
  all.slip.kind = SlipKind::kSeveral;
  all.slip.penalty = penalty;
  all.value = std::move(path->value);
  all.cost = path->cost;
  all.gain = -path->cost - penalty;
  return all;
}

}  // namespace

std::vector<TypoAnswer> FindTypoAnswers(const composer::Table& table,
                                   absl::string_view raw,
                                   const TypoCostFn& cost,
                                   const ReadingScoreFn& score,
                                   const TypoAnswerOptions& options) {
  std::vector<TypoAnswer> answers;
  if (raw.empty() || raw.size() > options.max_raw) return answers;
  // すごいｗ, 草www: a laugh at the end is no slip (show and now are words).
  if (const size_t end = raw.find_last_not_of('w');
      end != absl::string_view::npos && end > 0 && end + 1 < raw.size() &&
      !RomajiReading(table, raw.substr(0, end + 1)).empty() &&
      absl::StrContains("aiueon-", raw[end]) &&
      !(options.english && EnglishLexicon::WordCost(raw) > 0)) {
    return answers;
  }
  TypoSearchOptions search;
  search.max_results = options.max_results;
  search.min_gain = score ? kScoredMinGain : kMaybe;
  if (score) {
    search.doubtful_cost = kDoubtfulCost;
    search.doubtful_min_gain = kDoubtfulMinGain;
  }
  if (options.english) {
    search.english = [](absl::string_view word, bool whole) {
      const int known = EnglishLexicon::WordCost(word);
      if (known > 0 || !whole) return known;
      // Letters without a vowel are no slip of Japanese: hp, wwf.
      if (word.size() <= 6 &&
          word.find_first_of("aiueo-,.") == absl::string_view::npos) {
        return kNoVowels;
      }
      // One word, not a sentence with some letters left over.
      constexpr size_t kLongestUnknown = 16;
      if (word.size() < 4 || word.size() > kLongestUnknown ||
          !std::all_of(word.begin(), word.end(), absl::ascii_isalpha)) {
        return 0;
      }
      return EnglishLexicon::SpellingCost(word) + kUnknownEnglish;
    };
    search.written = EnglishLexicon::Written;
    search.abbreviation = kNoVowels;
    if (score) search.spoken = kSpoken;
  }
  std::string text(raw);
  for (int slips = 0; slips < options.max_slips; ++slips) {
    TypoSearchResult result = SearchTypos(table, text, cost, search);
    if (slips == 0 && result.typed_has_leftover &&
        std::none_of(result.found.begin(), result.found.end(),
                     [&](const TypoFound& one) {
                       return one.slip.kind != SlipKind::kEnglish ||
                              EnglishLexicon::WordCost(one.slip.raw) > 0 ||
                              one.value != one.slip.raw;
                     })) {
      if (std::optional<TypoFound> several =
              SearchSeveral(table, text, cost, score, options.max_slips);
          several.has_value()) {
        result.found.push_back(*std::move(several));
      }
    }
    if (result.found.empty()) break;
    const bool scored =
        result.typed_has_leftover
            ? AddScoresOfLeftover(text, score, &result.found)
            : AddScores(result.typed_kana, score, &result.found);
    if (!scored) {
      std::erase_if(result.found,
                    [](const TypoFound& one) { return one.spoken_only; });
      if (result.found.empty()) break;
    }
    // An English word without any slip (file, notion) is likelier than a
    // Japanese one with a slip (フェ, 後の).
    // With letters left over (mailの, testの) there is a slip or a word for
    // certain: an everyday word of four letters is no accident.
    const auto english_as_it_is = [&](const TypoFound& one) {
      if (one.slip.kind != SlipKind::kEnglish || one.slip.raw != text) {
        return false;
      }
      return result.typed_has_leftover
                 ? HasEverydayEnglish(one.value, kSurelyEnglishLetters)
                 : one.gain >= kMaybe;
    };
    // ... so where a slip would be shown, the word is.
    const bool slip_is_sure = std::any_of(
        result.found.begin(), result.found.end(), [&](const TypoFound& one) {
          return one.slip.kind != SlipKind::kEnglish &&
                 one.gain >= (scored ? kScoredSure : kSure);
        });
    std::stable_sort(result.found.begin(), result.found.end(),
                     [&](const TypoFound& x, const TypoFound& y) {
                       return x.gain > y.gain;
                     });
    // With letters left over it only goes before a Japanese slip: another way
    // to see English in them (email, not 絵mail) is as good a guess.
    if (!result.typed_has_leftover ||
        result.found.front().slip.kind != SlipKind::kEnglish) {
      std::stable_partition(result.found.begin(), result.found.end(),
                            english_as_it_is);
    }
    std::vector<TypoAnswer> step;
    for (TypoFound& one : result.found) {
      TypoAnswer answer;
      if (result.typed_has_leftover) {
        answer.sure = true;
      } else {
        answer.sure = one.gain >= (scored ? kScoredSure : kSure) ||
                      (english_as_it_is(one) &&
                       (one.gain >= kSure || slip_is_sure));
        if (one.gain < (scored ? kScoredMaybe : kMaybe)) continue;
      }
      answer.value = std::move(one.value);
      answer.raw = std::move(one.slip.raw);
      answer.kana = std::move(one.slip.kana);
      answer.kind = one.slip.kind;
      answer.score = one.gain;
      step.push_back(std::move(answer));
    }
    if (step.empty()) break;
    if (slips > 0 && !step.front().sure) break;
    // Another slip in the same text: the corrected text is searched again.
    const bool again =
        step.front().sure && step.front().kind != SlipKind::kEnglish;
    text = step.front().raw;
    if (slips == 0) {
      answers = std::move(step);
    } else {
      answers.insert(answers.begin(), std::move(step.front()));
    }
    if (!again) break;
  }
  if (answers.size() > options.max_results) answers.resize(options.max_results);
  return answers;
}

namespace {
struct Last {
  std::mutex mutex;
  std::string raw;
  std::vector<TypoAnswer> answers;
};
Last& LastState() {
  static Last* last = new Last();
  return *last;
}
}  // namespace

// static
void LastTypoAnswers::Set(absl::string_view raw,
                          std::vector<TypoAnswer> answers) {
  Last& last = LastState();
  std::lock_guard<std::mutex> lock(last.mutex);
  last.raw = std::string(raw);
  last.answers = std::move(answers);
}

// static
std::vector<TypoAnswer> LastTypoAnswers::Get(absl::string_view raw) {
  Last& last = LastState();
  std::lock_guard<std::mutex> lock(last.mutex);
  if (raw.empty() || last.raw != raw) return {};
  return last.answers;
}

}  // namespace mozc::prediction
