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

// Score requests to the Zenz scorer: how likely the model finds a reading.
//
// They travel as an ordinary request whose prompt starts with U+EE0F (no
// conversion prompt does), so the wire protocol stays as it is:
//
//   U+EE0F prefix TAB rest LF prefix TAB rest ...
//
// The scorer lets llama-server generate exactly `rest` after U+EE00 `prefix`
// (a grammar allows nothing else) and answers with the log probability of
// every character, one line per item. When the time runs out after the first
// two items, the lines it has are the answer. Header only: the scorer executables and
// the session use it.

#ifndef MOZC_ZENZ_ZENZ_SCORE_PROMPT_H_
#define MOZC_ZENZ_ZENZ_SCORE_PROMPT_H_

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>

namespace mozc {
namespace zenz {

inline constexpr std::string_view kZenzScoreMark = "\xEE\xB8\x8F";
inline constexpr size_t kZenzScoreMaxItems = 4;
inline constexpr size_t kZenzScoreMinLines = 2;
inline constexpr size_t kZenzScoreMaxChars = 96;
// A character the model finds impossible counts as this.
inline constexpr double kZenzScoreFloor = -15.0;

struct ZenzScoreItem {
  std::string prefix;
  std::string rest;
};

// Only katakana, ー and 、。 (all of them 3 bytes from E3): nothing that could
// mean something in JSON or in a grammar.
inline bool IsZenzScoreText(std::string_view text) {
  if (text.size() % 3 != 0 || text.size() / 3 > kZenzScoreMaxChars) {
    return false;
  }
  for (size_t i = 0; i < text.size(); i += 3) {
    const auto at = [&](size_t k) {
      return static_cast<unsigned char>(text[i + k]);
    };
    if (at(0) != 0xE3) return false;
    const bool katakana = (at(1) == 0x82 && at(2) >= 0xA1 && at(2) <= 0xBF) ||
                          (at(1) == 0x83 && at(2) >= 0x80 && at(2) <= 0xBE);
    const bool mark = at(1) == 0x80 && (at(2) == 0x81 || at(2) == 0x82);
    if (!katakana && !mark) return false;
  }
  return true;
}

inline bool IsZenzScorePrompt(std::string_view prompt) {
  return prompt.substr(0, kZenzScoreMark.size()) == kZenzScoreMark;
}

// "" when an item cannot be asked for.
inline std::string BuildZenzScorePrompt(
    const std::vector<ZenzScoreItem>& items) {
  if (items.empty() || items.size() > kZenzScoreMaxItems) return "";
  std::string out(kZenzScoreMark);
  for (size_t i = 0; i < items.size(); ++i) {
    if (!IsZenzScoreText(items[i].prefix) || items[i].rest.empty() ||
        !IsZenzScoreText(items[i].rest)) {
      return "";
    }
    if (i > 0) out += '\n';
    out += items[i].prefix;
    out += '\t';
    out += items[i].rest;
  }
  return out;
}

inline bool ParseZenzScorePrompt(std::string_view prompt,
                                 std::vector<ZenzScoreItem>* items) {
  items->clear();
  if (!IsZenzScorePrompt(prompt)) return false;
  prompt.remove_prefix(kZenzScoreMark.size());
  while (true) {
    const size_t end = std::min(prompt.find('\n'), prompt.size());
    const std::string_view line = prompt.substr(0, end);
    const size_t tab = line.find('\t');
    if (tab == std::string_view::npos || items->size() >= kZenzScoreMaxItems) {
      return false;
    }
    ZenzScoreItem item{std::string(line.substr(0, tab)),
                       std::string(line.substr(tab + 1))};
    if (!IsZenzScoreText(item.prefix) || item.rest.empty() ||
        !IsZenzScoreText(item.rest)) {
      return false;
    }
    items->push_back(std::move(item));
    if (end == prompt.size()) return true;
    prompt.remove_prefix(end + 1);
  }
}

// The body of the llama-server request for one item.
inline std::string BuildZenzScoreJsonBody(const ZenzScoreItem& item) {
  std::string body = "{\"prompt\":\"\\uee00";
  body += item.prefix;
  body += "\",\"n_predict\":" + std::to_string(item.rest.size() / 3);
  body += ",\"temperature\":0.0,\"n_probs\":1,\"post_sampling_probs\":false";
  body += ",\"stream\":false,\"cache_prompt\":true";
  body += ",\"grammar\":\"root ::= \\\"" + item.rest + "\\\"\"}";
  return body;
}

// One line of the answer: the log probabilities, separated by blanks. "" when
// the response does not hold one for every character.
inline std::string ZenzScoreLineFromJson(std::string_view json,
                                         const ZenzScoreItem& item) {
  size_t at = json.find("\"completion_probabilities\"");
  if (at == std::string_view::npos) return "";
  std::string line;
  const size_t expected = item.rest.size() / 3;
  constexpr std::string_view kLogprob = "\"logprob\":";
  constexpr std::string_view kTop = "\"top_logprobs\":[";
  for (size_t n = 0; n < expected; ++n) {
    at = json.find(kLogprob, at);
    if (at == std::string_view::npos) return "";
    at += kLogprob.size();
    const std::string number(json.substr(at, 32));
    char* end = nullptr;
    double value = std::strtod(number.c_str(), &end);
    if (end == number.c_str() || !std::isfinite(value)) {
      value = kZenzScoreFloor;  // null: nothing left of it
    }
    char text[32];
    std::snprintf(text, sizeof(text), "%s%.3f", n > 0 ? " " : "",
                  std::max(value, kZenzScoreFloor));
    line += text;
    // The list of the most likely characters has the same field names.
    at = json.find(kTop, at);
    if (at == std::string_view::npos) return "";
    at = json.find("}]", at);
    if (at == std::string_view::npos) return "";
  }
  return line;
}

// The answer of the scorer, one vector per item, for the first items (at least
// two, or all of them). False when it does not fit
// the question (for example from an older scorer that is still running).
inline bool ParseZenzScores(std::string_view value,
                            const std::vector<ZenzScoreItem>& items,
                            std::vector<std::vector<double>>* scores) {
  scores->clear();
  const std::string text(value);
  const char* at = text.c_str();
  for (size_t i = 0; i < items.size(); ++i) {
    std::vector<double>& line = scores->emplace_back();
    for (size_t n = 0; n < items[i].rest.size() / 3; ++n) {
      char* end = nullptr;
      const double score = std::strtod(at, &end);
      if (end == at || !(score <= 0.0)) return false;
      line.push_back(score);
      at = end;
    }
    if (*at == '\0' && i > 0) return true;
    if (i + 1 < items.size() && *at++ != '\n') return false;
  }
  return *at == '\0';
}

}  // namespace zenz
}  // namespace mozc

#endif  // MOZC_ZENZ_ZENZ_SCORE_PROMPT_H_
