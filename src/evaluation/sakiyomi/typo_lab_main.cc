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

// Prints, for every line "id<TAB>romaji" of a file, what typing correction
// finds with the real dictionary (a tool for measuring thresholds).

#include <algorithm>
#include <chrono>  // NOLINT
#include <fstream>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "absl/flags/flag.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/str_split.h"
#include "absl/strings/string_view.h"
#include "base/init_mozc.h"
#include "base/util.h"
#include "composer/table.h"
#include "converter/immutable_converter.h"
#include "converter/segments.h"
#include "data_manager/data_manager.h"
#include "data_manager/oss/oss_data_manager.h"
#include "dictionary/dictionary_interface.h"
#include "dictionary/dictionary_token.h"
#include "engine/modules.h"
#include "prediction/english_words.h"
#include "prediction/typo_search.h"
#include "protocol/commands.pb.h"
#include "protocol/config.pb.h"
#include "request/options.h"

ABSL_FLAG(std::string, data_file, "",
          "Data set file to use in place of the built-in one (for example the "
          "one of a released build)");
ABSL_FLAG(std::string, input, "", "id<TAB>romaji lines");
ABSL_FLAG(int, top, 3, "how many to print");
ABSL_FLAG(bool, typed_only, false, "print the typed conversion only");
ABSL_FLAG(bool, english, true, "look for English words");
ABSL_FLAG(int, unknown_english, 3000, "added for words not in the list");
ABSL_FLAG(int, leftover_bonus, 3000, "for English in letters left over");
ABSL_FLAG(bool, dump_latin, false, "print the Latin words and stop");
ABSL_FLAG(int, min_gain, 0, "only changes with this gain");
ABSL_FLAG(bool, exhaustive, false, "whole sentences for every change");

int main(int argc, char** argv) {
  mozc::InitMozc(argv[0], &argc, &argv);
  std::unique_ptr<const mozc::DataManager> data =
      std::make_unique<mozc::oss::OssDataManager>();
  if (const std::string file = absl::GetFlag(FLAGS_data_file); !file.empty()) {
    auto loaded = mozc::DataManager::CreateFromFile(file);
    if (!loaded.ok()) return 1;
    data = *std::move(loaded);
  }
  auto modules = mozc::engine::Modules::Create(std::move(data));
  if (!modules.ok()) return 1;
  const mozc::ImmutableConverter converter(**modules);
  if (absl::GetFlag(FLAGS_dump_latin)) {
    // Every word of the dictionary written in Latin letters.
    class Dump : public mozc::dictionary::DictionaryInterface::Callback {
     public:
      ResultType OnToken(absl::string_view key, absl::string_view actual_key,
                         mozc::dictionary::Token token) override {
        for (const char c : token.value) {
          if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'))) {
            return TRAVERSE_CONTINUE;
          }
        }
        std::cout << token.value << "\t" << key << "\t" << token.cost << "\n";
        return TRAVERSE_CONTINUE;
      }
    } dump;
    for (char32_t c = 0x3041; c <= 0x3096; ++c) {
      for (char32_t d = 0x3041; d <= 0x30FC; ++d) {
        if (d == 0x3097) d = 0x30FC;
        for (char32_t e = 0x3041; e <= 0x30FC; ++e) {
          if (e == 0x3097) e = 0x30FC;
          (*modules)->GetDictionary().LookupPredictive(
              absl::StrCat(mozc::Util::CodepointToUtf8(c),
                           mozc::Util::CodepointToUtf8(d),
                           mozc::Util::CodepointToUtf8(e)),
              &dump);
        }
      }
    }
    return 0;
  }
  mozc::composer::Table table;
  table.InitializeWithRequestAndConfig(mozc::commands::Request(),
                                       mozc::config::Config());
  mozc::ConversionOptions options;
  options.request_type = mozc::RequestType::PREDICTION;
  options.max_conversion_candidates_size = 1;
  options.kana_modifier_insensitive_conversion = false;
  const auto cost =
      [&](absl::string_view kana) -> std::optional<mozc::prediction::TypoPath> {
    mozc::Segments segments;
    segments.InitForConvert(kana);
    if (!converter.Convert(options, &segments) ||
        segments.conversion_segments_size() != 1 ||
        segments.conversion_segment(0).candidates_size() == 0) {
      return std::nullopt;
    }
    const auto& c = segments.conversion_segment(0).candidate(0);
    if (c.key != kana) return std::nullopt;
    mozc::prediction::TypoPath path{c.cost, c.value, {}};
    for (const auto& phrase : c.inner_segments()) {
      path.phrases.push_back(
          static_cast<int>(mozc::Util::CharsLen(phrase.GetKey())));
    }
    return path;
  };
  mozc::prediction::TypoSearchOptions search;
  search.max_results = absl::GetFlag(FLAGS_top);
  search.min_gain = absl::GetFlag(FLAGS_min_gain);
  if (absl::GetFlag(FLAGS_english)) {
    search.english = [](absl::string_view word, bool whole) {
      const int cost = mozc::prediction::EnglishLexicon::WordCost(word);
      if (cost > 0 || !whole || word.size() < 4) return cost;
      return mozc::prediction::EnglishLexicon::SpellingCost(word) +
             absl::GetFlag(FLAGS_unknown_english);
    };
  }
  search.written = mozc::prediction::EnglishLexicon::Written;
  search.leftover_bonus = absl::GetFlag(FLAGS_leftover_bonus);
  search.exhaustive = absl::GetFlag(FLAGS_exhaustive);
  std::ifstream in(absl::GetFlag(FLAGS_input));
  std::string line;
  if (absl::GetFlag(FLAGS_typed_only)) {
    while (std::getline(in, line)) {
      const std::vector<std::string> f = absl::StrSplit(line, '\t');
      if (f.size() < 2) continue;
      const std::string kana = mozc::prediction::RomajiReading(table, f[1]);
      const auto typed = kana.empty() ? std::nullopt : cost(kana);
      std::cout << f[0] << "\t" << f[1] << "\t" << kana << "\t"
                << (typed.has_value() ? typed->value : "") << "\t"
                << (typed.has_value() ? typed->cost : 0) << "\n";
    }
    return 0;
  }
  while (std::getline(in, line)) {
    const std::vector<std::string> f = absl::StrSplit(line, '\t');
    if (f.size() < 2) continue;
    const auto t0 = std::chrono::steady_clock::now();
    const mozc::prediction::TypoSearchResult r = mozc::prediction::SearchTypos(
        table, f[1], cost, search);
    const double ms = std::chrono::duration<double, std::milli>(
                          std::chrono::steady_clock::now() - t0)
                          .count();
    const auto typed = r.typed_has_leftover ? std::nullopt : cost(r.typed_kana);
    std::cout << f[0] << "\t" << f[1] << "\t" << r.typed_kana << "\t"
              << (typed.has_value() ? typed->value : "") << "\t"
              << r.typed_cost << "\t" << r.conversions << "\t" << ms;
    for (const auto& t : r.found) {
      std::cout << "\t" << t.slip.raw << "|" << t.value << "|"
                << SlipKindName(t.slip.kind) << "|" << t.cost << "|" << t.gain << "|"
                << t.slip.kana;
    }
    std::cout << "\n";
  }
  return 0;
}
