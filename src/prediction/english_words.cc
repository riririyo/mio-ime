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

#include "prediction/english_words.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string>
#include <vector>

#include "absl/strings/string_view.h"
#include "base/embedded_file.h"

namespace mozc::prediction {
namespace {

#include "prediction/english_words_data.inc"

// "word size" lines, sorted by word.
absl::string_view Lines() {
  static const absl::string_view lines = LoadEmbeddedFile(kEnglishWords);
  return lines;
}

constexpr size_t kLetters = 27;  // 0 = start / end

size_t LetterOf(char c) {
  return c >= 'a' && c <= 'z' ? static_cast<size_t>(c - 'a' + 1) : 0;
}

// Letter trigram costs of the list, the common words counting more.
const std::vector<int>& Spelling() {
  static const std::vector<int>* table = [] {
    std::vector<double> count(kLetters * kLetters * kLetters, 0.0);
    std::vector<double> total(kLetters * kLetters, 0.0);
    std::vector<double> pair(kLetters * kLetters, 0.0);
    std::vector<double> single(kLetters, 0.0);
    const absl::string_view lines = Lines();
    size_t begin = 0;
    while (begin < lines.size()) {
      size_t end = lines.find('\n', begin);
      if (end == absl::string_view::npos) end = lines.size();
      const absl::string_view line = lines.substr(begin, end - begin);
      begin = end + 1;
      const size_t space = line.find(' ');
      if (space == absl::string_view::npos) continue;
      const double weight = line.substr(space + 1, 2) < "30" ? 4.0 : 1.0;
      size_t a = 0, b = 0;
      for (size_t i = 0; i <= space; ++i) {
        const size_t c = i < space ? LetterOf(line[i]) : 0;
        count[(a * kLetters + b) * kLetters + c] += weight;
        total[a * kLetters + b] += weight;
        pair[b * kLetters + c] += weight;
        single[b] += weight;
        a = b;
        b = c;
      }
    }
    auto* costs = new std::vector<int>(count.size());
    for (size_t ab = 0; ab < total.size(); ++ab) {
      const size_t b = ab % kLetters;
      for (size_t c = 0; c < kLetters; ++c) {
        const double bigram =
            (pair[b * kLetters + c] + 0.5) / (single[b] + 0.5 * kLetters);
        const double p =
            (count[ab * kLetters + c] + 20 * bigram) / (total[ab] + 20);
        (*costs)[ab * kLetters + c] =
            static_cast<int>(std::lround(-500.0 * std::log(p)));
      }
    }
    return costs;
  }();
  return *table;
}

// What follows "word " on its line, or "".
absl::string_view Find(absl::string_view word) {
  if (word.empty()) return "";
  const absl::string_view lines = Lines();
  size_t low = 0, high = lines.size();  // both at the start of a line
  while (low < high) {
    size_t mid = low + (high - low) / 2;
    while (mid > low && lines[mid - 1] != '\n') --mid;
    size_t end = lines.find('\n', mid);
    if (end == absl::string_view::npos) end = lines.size();
    const absl::string_view line = lines.substr(mid, end - mid);
    const size_t space = line.find(' ');
    if (space == absl::string_view::npos) return "";
    const absl::string_view found = line.substr(0, space);
    if (found == word) return line.substr(space + 1);
    if (found < word) {
      low = std::min(end + 1, lines.size());
    } else {
      high = mid;
    }
  }
  return "";
}

}  // namespace

// static
int EnglishLexicon::Size(absl::string_view word) {
  int size = 0;
  for (const char c : Find(word)) {
    if (c < '0' || c > '9') break;
    size = size * 10 + (c - '0');
  }
  return size;
}

// static
std::string EnglishLexicon::Written(absl::string_view word) {
  const absl::string_view rest = Find(word);
  const size_t space = rest.find(' ');
  return std::string(space == absl::string_view::npos ? word
                                                      : rest.substr(space + 1));
}

// static
int EnglishLexicon::WordCost(absl::string_view word) {
  const int size = Size(word);
  if (size == 0) return 0;
  const int cost = size <= 10   ? 8000
                   : size <= 20 ? 8500
                   : size <= 35 ? 9500
                   : size <= 40 ? 10500
                   : size <= 55 ? 11000
                                : 11500;
  // Very short words are easily something else: OK and TV (the common ones
  // with a written form) are in Japanese text, "is" and "at" hardly are.
  if (word.size() <= 2) {
    if (size <= 20) return Written(word) == word ? cost + 4500 : cost;
    return cost + 1500;
  }
  return word.size() == 3 ? cost + 500 : cost;
}

// static
int EnglishLexicon::SpellingCost(absl::string_view letters) {
  const std::vector<int>& costs = Spelling();
  int cost = 0;
  size_t a = 0, b = 0;
  for (size_t i = 0; i <= letters.size(); ++i) {
    const size_t c = i < letters.size() ? LetterOf(letters[i]) : 0;
    cost += costs[(a * kLetters + b) * kLetters + c];
    a = b;
    b = c;
  }
  return cost;
}

}  // namespace mozc::prediction
