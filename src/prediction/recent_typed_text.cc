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


#include "prediction/recent_typed_text.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <mutex>  // NOLINT
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "absl/strings/string_view.h"
#include "prediction/topic_memory.h"

namespace mozc::prediction {
namespace {

constexpr absl::string_view kMaskChar = "＊";

size_t CharsLen(absl::string_view s) {
  size_t n = 0;
  for (const char c : s) {
    if ((static_cast<unsigned char>(c) & 0xC0) != 0x80) ++n;
  }
  return n;
}

// The last `chars` characters of `s`.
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

// Masked runs ("＊＊＊") become a line break: the characters behind them are
// unknown and must not be guessed at.
std::string DropMasked(absl::string_view text) {
  std::string out;
  out.reserve(text.size());
  bool in_mask = false;
  while (!text.empty()) {
    if (text.substr(0, kMaskChar.size()) == kMaskChar) {
      if (!in_mask && !out.empty() && out.back() != '\n') out.push_back('\n');
      in_mask = true;
      text.remove_prefix(kMaskChar.size());
      continue;
    }
    in_mask = false;
    out.push_back(text.front());
    text.remove_prefix(1);
  }
  while (!out.empty() && out.back() == '\n') out.pop_back();
  size_t start = 0;
  while (start < out.size() && out[start] == '\n') ++start;
  return out.substr(start);
}

}  // namespace

// static
RecentTypedText& RecentTypedText::Global() {
  static RecentTypedText* instance = new RecentTypedText();
  return *instance;
}

// static
std::string RecentTypedText::NormalizeApp(absl::string_view app) {
  const size_t slash = app.find_last_of("/\\");
  if (slash != absl::string_view::npos) app.remove_prefix(slash + 1);
  while (!app.empty() && (app.front() == ' ' || app.front() == '\t')) {
    app.remove_prefix(1);
  }
  while (!app.empty() && (app.back() == ' ' || app.back() == '\t')) {
    app.remove_suffix(1);
  }
  std::string out(app);
  for (char& c : out) {
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  }
  return out;
}

// static
double RecentTypedText::PieceWeight(int64_t age_ms, bool same_app) {
  if (age_ms < 0) age_ms = 0;
  double w;
  if (age_ms <= kRecentMs) {
    w = kRecentWeight *
        std::pow(0.5, static_cast<double>(age_ms) / kRecentHalfLifeMs);
  } else {
    w = std::max(kOldFloor,
                 kOldWeight * std::pow(0.5, static_cast<double>(
                                                age_ms - kRecentMs) /
                                                kOldHalfLifeMs));
  }
  return same_app ? w : w * kOtherAppFactor;
}

void RecentTypedText::Replace(std::vector<Piece> pieces, int64_t retention_ms) {
  // Newest first, until the limits are reached.
  std::vector<Stored> kept;
  size_t chars = 0;
  for (auto it = pieces.rbegin(); it != pieces.rend(); ++it) {
    if (kept.size() >= kMaxPieces || chars >= kMaxChars) break;
    std::string text = DropMasked(it->text);
    if (text.empty()) continue;
    size_t n = CharsLen(text);
    if (chars + n > kMaxChars) {
      text = std::string(LastChars(text, kMaxChars - chars));
      n = CharsLen(text);
    }
    Stored s;
    s.time_ms = it->time_ms;
    s.app = NormalizeApp(it->app);
    s.chars = n;
    s.words = TopicMemory::ExtractWords(text);
    s.text = std::move(text);
    chars += n;
    kept.push_back(std::move(s));
  }
  std::reverse(kept.begin(), kept.end());
  std::lock_guard<std::mutex> lock(mutex_);
  enabled_ = true;
  retention_ms_ = retention_ms;
  pieces_ = std::move(kept);
}

void RecentTypedText::Disable() {
  std::lock_guard<std::mutex> lock(mutex_);
  enabled_ = false;
  pieces_.clear();
}

bool RecentTypedText::enabled() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return enabled_;
}

bool RecentTypedText::empty() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return pieces_.empty();
}

void RecentTypedText::SetExcludedApps(absl::string_view exclude_apps,
                                      ExcludeMatcher matcher) {
  std::lock_guard<std::mutex> lock(mutex_);
  exclude_apps_ = std::string(exclude_apps);
  matcher_ = matcher;
}

bool RecentTypedText::IsExcludedApp(absl::string_view app) const {
  const std::string name = NormalizeApp(app);
  std::lock_guard<std::mutex> lock(mutex_);
  if (!enabled_ || matcher_ == nullptr || exclude_apps_.empty() ||
      name.empty()) {
    return false;
  }
  return matcher_(name, exclude_apps_);
}

std::vector<std::pair<std::string, double>> RecentTypedText::WeightedWords(
    int64_t now_ms, absl::string_view app, size_t limit) const {
  std::vector<std::pair<std::string, double>> out;
  const std::string current = NormalizeApp(app);
  std::lock_guard<std::mutex> lock(mutex_);
  if (!enabled_ || pieces_.empty()) return out;
  if (matcher_ != nullptr && !exclude_apps_.empty() && !current.empty() &&
      matcher_(current, exclude_apps_)) {
    return out;
  }
  // Product of (1 - w) of every mention.
  std::unordered_map<std::string, double> miss;
  size_t chars = 0;
  for (auto it = pieces_.rbegin(); it != pieces_.rend(); ++it) {
    const int64_t age = now_ms - it->time_ms;
    if (age > kRecentMs && chars >= kMinChars) break;
    if (retention_ms_ > 0 && age > retention_ms_) break;
    chars += it->chars;
    const bool same_app =
        current.empty() || it->app.empty() || it->app == current;
    const double w = PieceWeight(age, same_app);
    for (const std::string& word : it->words) {
      auto [m, inserted] = miss.emplace(word, 1.0);
      m->second *= (1.0 - w);
    }
  }
  out.reserve(miss.size());
  for (const auto& [word, m] : miss) out.emplace_back(word, 1.0 - m);
  std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) {
    if (a.second != b.second) return a.second > b.second;
    return a.first < b.first;
  });
  if (out.size() > limit) out.resize(limit);
  return out;
}

std::string RecentTypedText::RecentText(int64_t now_ms, absl::string_view app,
                                        size_t max_chars,
                                        absl::string_view field_text) const {
  const std::string current = NormalizeApp(app);
  if (current.empty() || max_chars == 0) return "";
  std::vector<std::string> parts;  // newest first
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!enabled_ || pieces_.empty()) return "";
    if (matcher_ != nullptr && !exclude_apps_.empty() &&
        matcher_(current, exclude_apps_)) {
      return "";
    }
    size_t chars = 0;
    bool overlap_checked = field_text.empty();
    for (auto it = pieces_.rbegin(); it != pieces_.rend(); ++it) {
      if (chars >= max_chars) break;
      if (now_ms - it->time_ms > kRecentMs) break;
      if (retention_ms_ > 0 && now_ms - it->time_ms > retention_ms_) break;
      if (it->app != current) continue;
      absl::string_view text = it->text;
      if (!overlap_checked) {
        // What the field shows was (mostly) typed just now: the newest pieces
        // are already in it.
        if (field_text.find(text) != absl::string_view::npos) continue;
        if (text.size() > field_text.size() &&
            text.substr(text.size() - field_text.size()) == field_text) {
          text.remove_suffix(field_text.size());
        }
        overlap_checked = true;
      }
      if (text.empty()) continue;
      const absl::string_view tail = LastChars(text, max_chars - chars);
      chars += CharsLen(tail);
      parts.emplace_back(tail);
    }
  }
  std::string out;
  for (auto it = parts.rbegin(); it != parts.rend(); ++it) {
    if (!out.empty()) out.push_back('\n');
    out.append(*it);
  }
  return out;
}

void RecentTypedText::ClearForTest() {
  std::lock_guard<std::mutex> lock(mutex_);
  enabled_ = false;
  retention_ms_ = 0;
  pieces_.clear();
  exclude_apps_.clear();
  matcher_ = nullptr;
}

}  // namespace mozc::prediction
