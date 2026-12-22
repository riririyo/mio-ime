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

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "absl/strings/string_view.h"
#include "prediction/app_tone.h"
#include "prediction/recent_typed_text.h"
#include "prediction/topic_clusters.h"
#include "prediction/topic_memory.h"
#include "protocol/commands.pb.h"
#include "protocol/config.pb.h"
#include "request/conversion_request.h"

namespace mozc::prediction {
namespace {

// Hand-written clues for homophones whose topic words fall in other
// clusters of the table (公演 and ライブ are not in one cluster). Kept small
// on purpose; see SAKIYOMI.md "Homophones that fit the topic".
struct Clue {
  const char* target;
  const char* clue;
  double weight;
};
constexpr Clue kClues[] = {
    // 公演 (a show)
    {"公演", "ライブ", 1.0},
    {"公演", "コンサート", 1.0},
    {"公演", "武道館", 1.0},
    {"公演", "舞台", 1.0},
    {"公演", "劇場", 1.0},
    {"公演", "演劇", 1.0},
    {"公演", "千秋楽", 1.0},
    {"公演", "ツアー", 0.8},
    {"公演", "バンド", 0.8},
    {"公演", "チケット", 0.7},
    {"公演", "音楽", 0.6},
    // 講演 (a talk)
    {"講演", "セミナー", 1.0},
    {"講演", "講師", 1.0},
    {"講演", "登壇", 1.0},
    {"講演", "基調", 1.0},
    {"講演", "聴講", 1.0},
    {"講演", "演題", 1.0},
    {"講演", "学会", 0.8},
    // 公園 (a park)
    {"公園", "遊具", 1.0},
    {"公園", "散歩", 0.7},
    {"公園", "砂場", 1.0},
    {"公園", "ブランコ", 1.0},
    {"公園", "噴水", 0.8},
    {"公園", "花見", 0.7},
    {"公園", "ベンチ", 0.6},
    // 機械 (a machine)
    {"機械", "工場", 0.8},
    {"機械", "製造", 0.8},
    {"機械", "部品", 0.8},
    {"機械", "設備", 0.8},
    {"機械", "ロボット", 0.8},
    {"機械", "モーター", 0.8},
    {"機械", "故障", 0.7},
    {"機械", "エンジン", 0.7},
    // 機会 (a chance)
    {"機会", "チャンス", 1.0},
    {"機会", "貴重", 1.0},
    {"機会", "絶好", 1.0},
    {"機会", "面接", 0.7},
    {"機会", "交流", 0.7},
    {"機会", "発表", 0.6},
    {"機会", "会議", 0.6},
    // 機能 (a feature)
    {"機能", "搭載", 1.0},
    {"機能", "実装", 1.0},
    {"機能", "不具合", 0.8},
    {"機能", "バグ", 0.8},
    {"機能", "アップデート", 0.8},
    {"機能", "設定", 0.7},
    {"機能", "アプリ", 0.7},
};

bool IsClueWord(absl::string_view word) {
  for (const Clue& c : kClues) {
    if (word == c.clue) return true;
  }
  return false;
}

bool IsKnownWord(absl::string_view word) {
  return TopicClusters::Lookup(word).fine >= 0 || IsClueWord(word);
}

size_t CharLen(unsigned char c) {
  return c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
}

bool IsKanjiOnly(absl::string_view word, size_t* chars) {
  size_t n = 0;
  for (size_t i = 0; i < word.size();) {
    const unsigned char c = static_cast<unsigned char>(word[i]);
    const size_t len = CharLen(c);
    if (len != 3 || c < 0xE4 || c > 0xE9) return false;
    i += len;
    ++n;
  }
  *chars = n;
  return n > 0;
}

// Byte offsets of the characters of `word` (plus its end).
std::vector<size_t> CharOffsets(absl::string_view word) {
  std::vector<size_t> out;
  for (size_t i = 0; i < word.size();) {
    out.push_back(i);
    i += CharLen(static_cast<unsigned char>(word[i]));
  }
  out.push_back(word.size());
  return out;
}

// "設定画面" -> {"設定", "画面"}: the known words found from left to right,
// longest first.
std::vector<std::string> SplitKnown(absl::string_view word) {
  std::vector<std::string> parts;
  const std::vector<size_t> off = CharOffsets(word);
  const size_t n = off.size() - 1;
  size_t i = 0;
  while (i + 1 < n) {
    bool found = false;
    for (size_t len = std::min<size_t>(6, n - i); len >= 2; --len) {
      const absl::string_view sub = word.substr(off[i], off[i + len] - off[i]);
      if (IsKnownWord(sub)) {
        parts.emplace_back(sub);
        i += len;
        found = true;
        break;
      }
    }
    if (!found) ++i;
  }
  return parts;
}

absl::string_view LastChars(absl::string_view s, size_t chars) {
  size_t pos = s.size();
  size_t n = 0;
  while (pos > 0 && n < chars) {
    --pos;
    while (pos > 0 && (static_cast<unsigned char>(s[pos]) & 0xC0) == 0x80) {
      --pos;
    }
    ++n;
  }
  return s.substr(pos);
}

void MergeMax(std::unordered_map<std::string, double>* words,
              const std::string& word, double weight) {
  if (weight <= 0.0) return;
  double& slot = (*words)[word];
  slot = std::max(slot, std::min(1.0, weight));
}

void AddWord(std::unordered_map<std::string, double>* words,
             const std::string& word, double weight) {
  MergeMax(words, word, weight);
  size_t chars = 0;
  if (IsKanjiOnly(word, &chars) && chars >= 3 && !IsKnownWord(word)) {
    for (const std::string& part : SplitKnown(word)) {
      MergeMax(words, part, weight);
    }
  }
}

int64_t NowSecondsOf(int64_t now_ms) { return now_ms / 1000; }

}  // namespace

// static
TopicContext::Words TopicContext::MergeWords(const Sources& sources) {
  std::unordered_map<std::string, double> merged;
  // 1. The field.
  const absl::string_view near =
      LastChars(sources.field_text, kFieldNearChars);
  absl::string_view far = sources.field_text.substr(
      0, sources.field_text.size() - near.size());
  far = LastChars(far, kFieldFarChars);
  for (const std::string& w : RecentTypedText::TopicWords(far)) {
    AddWord(&merged, w, kFieldFarWeight);
  }
  for (const std::string& w : RecentTypedText::TopicWords(near)) {
    AddWord(&merged, w, kFieldNearWeight);
  }
  // 2. モジレコ, 3. TopicMemory.
  for (const auto& [w, weight] : sources.history) AddWord(&merged, w, weight);
  for (const auto& [w, weight] : sources.memory) AddWord(&merged, w, weight);

  Words out(merged.begin(), merged.end());
  std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) {
    if (a.second != b.second) return a.second > b.second;
    return a.first < b.first;
  });
  return out;
}

// static
TopicContext::Evidence TopicContext::Build(const Sources& sources) {
  Evidence evidence;
  evidence.legacy = TopicClusters::BuildEvidence(sources.memory);
  const Words merged = MergeWords(sources);
  evidence.all = TopicClusters::BuildEvidence(merged);
  for (const auto& [word, weight] : merged) {
    const TopicClusters::Ids ids = TopicClusters::Lookup(word);
    if (ids.fine >= 0) ++evidence.fine_words[ids.fine];
  }
  evidence.words.insert(merged.begin(), merged.end());
  return evidence;
}

// static
double TopicContext::ClueWeight(absl::string_view target,
                                absl::string_view clue) {
  for (const Clue& c : kClues) {
    if (target == c.target && clue == c.clue) return c.weight;
  }
  return 0.0;
}

// static
double TopicContext::Strength(absl::string_view value,
                              const Evidence& evidence) {
  if (value.empty() || evidence.all.empty()) return 0.0;
  double cluster = 0.0;
  int support = 0;
  const TopicClusters::Ids ids = TopicClusters::Lookup(value);
  if (ids.fine >= 0) {
    const auto f = evidence.all.fine.find(ids.fine);
    if (f != evidence.all.fine.end()) cluster = f->second;
    const auto n = evidence.fine_words.find(ids.fine);
    if (n != evidence.fine_words.end()) support = n->second;
  }
  double clue = 0.0;
  double best_clue = 0.0;
  for (const Clue& c : kClues) {
    if (value != c.target) continue;
    const auto it = evidence.words.find(c.clue);
    if (it == evidence.words.end()) continue;
    const double w = c.weight * it->second;
    clue += w;
    best_clue = std::max(best_clue, w);
    // A clue word of the same cluster is already counted.
    if (ids.fine < 0 || TopicClusters::Lookup(c.clue).fine != ids.fine) {
      ++support;
    }
  }
  if (clue > 0.0 && support >= kMinSupport) return cluster + clue;
  if (clue == 0.0 && support >= kMinClusterOnlySupport &&
      TopicClusters::FineSize(ids.fine) <= kMaxClusterOnlySize) {
    return cluster;
  }
  // One word alone: only a strong clue.
  return best_clue >= kMinStrength ? best_clue : 0.0;
}

// static
int TopicContext::Bonus(absl::string_view value, const Evidence& evidence,
                        absl::string_view top, int top_cost) {
  if (evidence.empty()) return 0;
  const int legacy = evidence.legacy.empty()
                         ? 0
                         : TopicClusters::Bonus(value, evidence.legacy, top,
                                                top_cost);
  const double strength = Strength(value, evidence);
  int bonus = 0;
  if (strength >= kMinStrength) {
    bonus = std::min(kMaxBonus,
                     static_cast<int>(strength * kBonusPerStrength));
  }
  return std::max(legacy, bonus);
}

// static
bool TopicContext::IsHiraganaOnly(absl::string_view text) {
  if (text.empty()) return false;
  for (size_t i = 0; i < text.size(); i += 3) {
    if (i + 3 > text.size()) return false;
    const unsigned char b0 = static_cast<unsigned char>(text[i]);
    const unsigned char b1 = static_cast<unsigned char>(text[i + 1]);
    const unsigned char b2 = static_cast<unsigned char>(text[i + 2]);
    if (b0 != 0xE3) return false;
    const int code = ((b0 & 0x0F) << 12) | ((b1 & 0x3F) << 6) | (b2 & 0x3F);
    if (!((code >= 0x3041 && code <= 0x309F) || code == 0x30FC)) return false;
  }
  return true;
}

// static
int TopicContext::BonusOver(absl::string_view value, absl::string_view top,
                            const Evidence& evidence, int top_cost) {
  if (IsHiraganaOnly(top)) return 0;
  return Bonus(value, evidence, top, top_cost);
}

// static
absl::string_view TopicContext::FieldTextOf(const ConversionRequest& request) {
  const absl::string_view generic = request.context().preceding_text();
  const absl::string_view zenz = request.context().zenz_preceding_text();
  return zenz.size() > generic.size() ? zenz : generic;
}

// static
bool TopicContext::MayUseContext(const ConversionRequest& request) {
  const config::Config& config = request.config();
  if (!config.run_with_you_continuation() || config.run_with_you_plain_mode()) {
    return false;
  }
  if (config.history_learning_level() == config::Config::NO_HISTORY) {
    return false;
  }
  if (request.incognito_mode() || request.context().is_private_input() ||
      request.context().non_prose_input_field()) {
    return false;
  }
  switch (request.composer().GetInputFieldType()) {
    case commands::Context::PASSWORD:
    case commands::Context::NUMBER:
    case commands::Context::TEL:
      return false;
    default:
      break;
  }
  const absl::string_view app = request.context().application_exe_name();
  if (AppTone::IsOff(app)) return false;
  if (RecentTypedText::Global().IsExcludedApp(app)) return false;
  return true;
}

// static
namespace {
std::atomic<bool> g_new_rules_enabled{true};
}  // namespace

// static
void TopicContext::SetNewRulesEnabledForEval(bool enabled) {
  g_new_rules_enabled.store(enabled);
}

// static
bool TopicContext::NewRulesEnabled() { return g_new_rules_enabled.load(); }

TopicContext::Evidence TopicContext::ForRequest(
    const ConversionRequest& request, int64_t now_ms) {
  const std::string app =
      AppTone::NormalizeExeName(request.context().application_exe_name());
  Sources sources;
  if (TopicMemory::Global().size() > 0) {
    sources.memory =
        TopicMemory::Global().Topics(NowSecondsOf(now_ms), 32, app);
  }
  if (!g_new_rules_enabled.load()) {
    Evidence evidence;
    evidence.legacy = TopicClusters::BuildEvidence(sources.memory);
    return evidence;
  }
  if (MayUseContext(request)) {
    sources.field_text = FieldTextOf(request);
    sources.history = RecentTypedText::Global().WeightedWords(now_ms, app, 64);
    return Build(sources);
  }
  Evidence evidence;
  evidence.legacy = TopicClusters::BuildEvidence(sources.memory);
  evidence.all = evidence.legacy;
  evidence.words.insert(sources.memory.begin(), sources.memory.end());
  return evidence;
}

}  // namespace mozc::prediction
