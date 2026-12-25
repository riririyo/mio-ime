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

#include "prediction/typo_search.h"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "absl/strings/ascii.h"
#include "absl/strings/match.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/string_view.h"
#include "base/embedded_file.h"
#include "composer/table.h"

namespace mozc::prediction {
namespace {

#include "prediction/kana_trigram.inc"

constexpr size_t kSymbols = 88;

absl::string_view Trigram() {
  static const absl::string_view table = LoadEmbeddedFile(kKanaTrigram);
  return table;
}

// The keys that romaji is made of.
constexpr absl::string_view kKeys = "aiueokstnhmyrwgzdbpjfc-";

bool IsVowel(char c) { return c != '\0' && std::strchr("aiueo", c) != nullptr; }

// Keys next to each other on a QWERTY keyboard.
absl::string_view Neighbours(char c) {
  static constexpr absl::string_view kNear[26] = {
      /*a*/ "qwsz",  /*b*/ "vghn", /*c*/ "xdfv",  /*d*/ "serfcx",
      /*e*/ "wsdr",  /*f*/ "drtgvc", /*g*/ "ftyhbv", /*h*/ "gyujnb",
      /*i*/ "ujko",  /*j*/ "huikmn", /*k*/ "jiolm", /*l*/ "kop",
      /*m*/ "njk",   /*n*/ "bhjm", /*o*/ "iklp",  /*p*/ "ol-",
      /*q*/ "was",   /*r*/ "edft", /*s*/ "awedxz", /*t*/ "rfgy",
      /*u*/ "yhji",  /*v*/ "cfgb", /*w*/ "qase",  /*x*/ "zsdc",
      /*y*/ "tghu",  /*z*/ "asx"};
  if (c < 'a' || c > 'z') return "";
  return kNear[c - 'a'];
}

// Characters that are not hiragana or ー.
size_t CountNotKana(absl::string_view text) {
  size_t n = 0;
  for (size_t i = 0; i + 2 < text.size(); i += 3) {
    const auto at = [&](size_t k) {
      return static_cast<unsigned char>(text[i + k]);
    };
    const bool hiragana =
        at(0) == 0xE3 && ((at(1) == 0x81 && at(2) >= 0x81) ||
                          (at(1) == 0x82 && at(2) <= 0x96));
    const bool long_mark = at(0) == 0xE3 && at(1) == 0x83 && at(2) == 0xBC;
    if (!hiragana && !long_mark) ++n;
  }
  return n;
}

int Penalty(SlipKind kind) {
  switch (kind) {
    case SlipKind::kDouble:
      return 2500;
    case SlipKind::kSwap:
      return 3000;
    case SlipKind::kExtra:
      return 3500;
    case SlipKind::kNear:
      return 3500;
    case SlipKind::kMissing:
      return 4000;
    case SlipKind::kVowel:
      return 3000;
    case SlipKind::kFar:
      return 5500;
    case SlipKind::kSeveral:
    case SlipKind::kEnglish:
    case SlipKind::kJapanese:
      return 0;
  }
  return 4000;
}

}  // namespace

const char* SlipKindName(SlipKind kind) {
  switch (kind) {
    case SlipKind::kSwap:
      return "swap";
    case SlipKind::kExtra:
      return "extra";
    case SlipKind::kMissing:
      return "missing";
    case SlipKind::kNear:
      return "near";
    case SlipKind::kVowel:
      return "vowel";
    case SlipKind::kDouble:
      return "double";
    case SlipKind::kFar:
      return "far";
    case SlipKind::kSeveral:
      return "several";
    case SlipKind::kEnglish:
      return "english";
    case SlipKind::kJapanese:
      return "japanese";
  }
  return "";
}

int KanaCost(absl::string_view kana) {
  const absl::string_view table = Trigram();
  if (table.size() != kSymbols * kSymbols * kSymbols) return 0;
  int cost = 0;
  size_t a = 0, b = 0;
  const auto add = [&](size_t c) {
    cost += static_cast<unsigned char>(
        table[(a * kSymbols + b) * kSymbols + c]);
    a = b;
    b = c;
  };
  for (size_t i = 0; i + 2 < kana.size(); i += 3) {
    const int c1 = static_cast<unsigned char>(kana[i + 1]);
    const int c2 = static_cast<unsigned char>(kana[i + 2]);
    if (static_cast<unsigned char>(kana[i]) != 0xE3) continue;
    const int code = 0x3000 + ((c1 & 0x3F) << 6) + (c2 & 0x3F);
    size_t symbol = 0;  // 、 and 。 end a run
    if (code >= 0x3041 && code <= 0x3096) {
      symbol = static_cast<size_t>(code - 0x3040);
    } else if (code == 0x30FC) {
      symbol = 87;
    }
    if (symbol == 0) {
      if (b != 0) add(0);
      a = b = 0;
      continue;
    }
    add(symbol);
  }
  if (b != 0) add(0);
  return cost * 32;
}

std::string RomajiReading(const composer::Table& table,
                          absl::string_view raw) {
  std::string out;
  std::string rest;  // pending letters, then the letter just added
  for (size_t i = 0; i <= raw.size(); ++i) {
    const bool end = i == raw.size();
    if (!end) rest.push_back(raw[i]);
    while (!rest.empty()) {
      if (!end && table.HasSubRules(rest)) break;  // may grow
      size_t length = 0;
      bool fixed = false;
      const composer::Entry* entry = table.LookUpPrefix(rest, &length, &fixed);
      if (entry == nullptr || length == 0) return "";
      if (entry->result().empty() && entry->pending() == rest) return "";
      absl::StrAppend(&out, entry->result());
      std::string next = absl::StrCat(entry->pending(), rest.substr(length));
      if (next.size() >= rest.size()) return "";
      rest = std::move(next);
    }
  }
  for (const char c : out) {
    if (static_cast<unsigned char>(c) < 0x80) return "";
  }
  return out;
}

std::vector<size_t> LeftoverPlaces(const composer::Table& table,
                                   absl::string_view raw) {
  std::vector<size_t> places;
  std::string rest;
  size_t end_of_rest = 0;
  for (size_t i = 0; i <= raw.size(); ++i) {
    const bool end = i == raw.size();
    if (!end) {
      rest.push_back(raw[i]);
      end_of_rest = i + 1;
    }
    while (!rest.empty()) {
      if (!end && table.HasSubRules(rest)) break;
      size_t length = 0;
      bool fixed = false;
      const composer::Entry* entry = table.LookUpPrefix(rest, &length, &fixed);
      std::string next;
      bool good = entry != nullptr && length > 0 &&
                  !(entry->result().empty() && entry->pending() == rest);
      if (good) {
        for (const char c : entry->result()) {
          if (static_cast<unsigned char>(c) < 0x80) good = false;
        }
        next = absl::StrCat(entry->pending(), rest.substr(length));
        if (next.size() >= rest.size()) good = false;
      }
      if (!good) {
        places.push_back(end_of_rest - rest.size());
        next = rest.substr(1);
      }
      rest = std::move(next);
    }
  }
  return places;
}

std::vector<Slip> OneSlipReadings(const composer::Table& table,
                                  absl::string_view raw) {
  std::map<std::string, Slip> by_kana;
  const std::string typed = RomajiReading(table, raw);
  // A slip never makes a symbol out of letters (zk is ↑).
  size_t symbols = 0;
  for (const char c : raw) {
    if (c == '.' || c == ',') ++symbols;
  }
  const auto add = [&](std::string changed, SlipKind kind) {
    std::string kana = RomajiReading(table, changed);
    if (kana.empty() || kana == typed || CountNotKana(kana) > symbols) return;
    const int penalty = Penalty(kind);
    auto [it, inserted] = by_kana.try_emplace(kana);
    if (!inserted && it->second.penalty <= penalty) return;
    it->second = Slip{std::move(changed), std::move(kana), kind, penalty};
  };
  const std::string text(raw);
  const size_t n = text.size();
  for (size_t i = 0; i < n; ++i) {
    const char c = text[i];
    if (i + 1 < n && c != text[i + 1]) {
      std::string s = text;
      std::swap(s[i], s[i + 1]);
      add(std::move(s), SlipKind::kSwap);
    }
    if (n > 1) {
      std::string s = text;
      s.erase(i, 1);
      const bool repeated = i > 0 && text[i - 1] == c;
      add(std::move(s), repeated ? SlipKind::kDouble : SlipKind::kExtra);
    }
    for (const char k : Neighbours(c)) {
      std::string s = text;
      s[i] = k;
      add(std::move(s), SlipKind::kNear);
    }
    if (IsVowel(c)) {
      for (const char k : absl::string_view("aiueo")) {
        if (k == c) continue;
        std::string s = text;
        s[i] = k;
        add(std::move(s), SlipKind::kVowel);
      }
    }
    if (typed.empty() && n > 4) {
      for (const char k : kKeys) {
        if (k == c) continue;
        std::string s = text;
        s[i] = k;
        add(std::move(s), SlipKind::kFar);
      }
    }
  }
  for (size_t i = 0; i <= n; ++i) {
    for (const char k : kKeys) {
      std::string s = text;
      s.insert(i, 1, k);
      const bool repeated =
          (i > 0 && text[i - 1] == k) || (i < n && text[i] == k);
      add(std::move(s), repeated ? SlipKind::kDouble : SlipKind::kMissing);
    }
  }
  std::vector<Slip> out;
  out.reserve(by_kana.size());
  for (auto& [kana, slip] : by_kana) out.push_back(std::move(slip));
  return out;
}

namespace {

std::vector<absl::string_view> Chars(absl::string_view text) {
  std::vector<absl::string_view> out;
  for (size_t i = 0; i < text.size();) {
    const unsigned char c = static_cast<unsigned char>(text[i]);
    const size_t n = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
    out.push_back(text.substr(i, n));
    i += n;
  }
  return out;
}

// text[begin, end) in characters (`chars` are views into one string).
absl::string_view Span(const std::vector<absl::string_view>& chars,
                       size_t begin, size_t end) {
  if (begin >= end) return "";
  const char* first = chars[begin].data();
  const char* last = chars[end - 1].data() + chars[end - 1].size();
  return absl::string_view(first, last - first);
}

// Every English word one slip away from `raw`, with the cost of word and slip.
void AddEnglishSlips(absl::string_view raw, const EnglishCostFn& english,
                     const std::function<void(std::string, int)>& add) {
  std::map<std::string, int> seen;
  const auto look = [&](std::string word, SlipKind kind) {
    const int penalty = Penalty(kind);
    const auto [it, inserted] = seen.try_emplace(word, penalty);
    if (!inserted) {
      if (it->second <= penalty) return;
      it->second = penalty;
    }
    if (const int cost = english(word, false); cost > 0) {
      add(std::move(word), cost + penalty);
    }
  };
  const std::string text(raw);
  for (size_t i = 0; i <= text.size(); ++i) {
    for (char k = 'a'; k <= 'z'; ++k) {
      std::string s = text;
      s.insert(i, 1, k);
      const bool repeated =
          (i > 0 && text[i - 1] == k) || (i < text.size() && text[i] == k);
      look(std::move(s), repeated ? SlipKind::kDouble : SlipKind::kMissing);
    }
    if (i == text.size()) break;
    if (i + 1 < text.size() && text[i] != text[i + 1]) {
      std::string s = text;
      std::swap(s[i], s[i + 1]);
      look(std::move(s), SlipKind::kSwap);
    }
    {
      std::string s = text;
      s.erase(i, 1);
      look(std::move(s), i > 0 && text[i - 1] == text[i] ? SlipKind::kDouble
                                                         : SlipKind::kExtra);
    }
    for (const char k : Neighbours(text[i])) {
      std::string s = text;
      s[i] = k;
      look(std::move(s), SlipKind::kNear);
    }
    if (IsVowel(text[i])) {
      for (const char k : absl::string_view("aiueo")) {
        if (k == text[i]) continue;
        std::string s = text;
        s[i] = k;
        look(std::move(s), SlipKind::kVowel);
      }
    }
  }
}

using ConvertFn = std::function<const std::optional<TypoPath>&(absl::string_view)>;

// ゆーえすびー for usb; "" for letters that are not read like that.
std::string LetterNames(absl::string_view letters) {
  static constexpr absl::string_view kNames[] = {
      "えー",   "びー",   "しー",     "でぃー", "いー",       "えふ",
      "じー",   "えいち", "あい",     "じぇー", "けー",       "える",
      "えむ",   "えぬ",   "おー",     "ぴー",   "きゅー",     "あーる",
      "えす",   "てぃー", "ゆー",     "ぶい",   "だぶりゅー", "えっくす",
      "わい",   "ぜっと"};
  std::string names;
  for (const char c : letters) {
    if (c < 'a' || c > 'z') return "";
    absl::StrAppend(&names, kNames[c - 'a']);
  }
  return names;
}

bool ParticleFollows(absl::string_view rest) {
  if (rest.empty()) return true;
  for (const absl::string_view particle :
       {"wo", "ga", "ha", "no", "ni", "de", "to", "mo", "ya", "kara", ",", "."}) {
    if (absl::StartsWith(rest, particle)) return true;
  }
  return false;
}

// Whether raw[begin, end) looks like an abbreviation typed in the middle of
// Japanese (pcを, dvdが): all the consonants between a vowel and a particle.
// The first letters of a syllable (sh, ky) and doubled ones (tt) are more
// likely a slip.
bool IsAbbreviation(absl::string_view raw, size_t begin, size_t end) {
  constexpr absl::string_view kConsonants = "bcdfghjklmnpqrstvwxyz";
  const absl::string_view part = raw.substr(begin, end - begin);
  if (part.size() < 2 || part.size() > 4 ||
      part.find_first_not_of(kConsonants) != absl::string_view::npos) {
    return false;
  }
  // Another consonant before it, or an n that ends the word before.
  if (begin > 0 && (absl::StrContains(kConsonants, raw[begin - 1]) ||
                    part[0] == 'n')) {
    return false;
  }
  for (size_t i = 1; i < part.size(); ++i) {
    if (part[i] == part[i - 1]) return false;
  }
  // The keys around "a" are the usual slip of it (bsni for bani).
  if (part.size() == 2 &&
      (absl::StrContains("yhsqwzx", part[1]))) {
    return false;
  }
  return ParticleFollows(raw.substr(end));
}

bool HasNoLower(absl::string_view word) {
  return std::none_of(word.begin(), word.end(), absl::ascii_islower);
}

// Whether letters are left over in this part.
bool LeftoverIn(const composer::Table& table, absl::string_view part) {
  const std::string kana = RomajiReading(table, part);
  return kana.empty() || absl::StrContains(kana, "てゃ");
}

// Kana are 3 bytes each.
absl::string_view Utf8FirstChar(absl::string_view kana) {
  return kana.substr(0, std::min<size_t>(3, kana.size()));
}

// English words in what was typed: all of it, or words in a sentence whose
// other letters are clean kana.
void AddEnglish(const composer::Table& table, absl::string_view raw,
                const TypoSearchOptions& options, const ConvertFn& convert,
                TypoSearchResult* result) {
  constexpr size_t kMinLetters = 2;
  constexpr size_t kMaxLetters = 16;
  constexpr size_t kMaxRaw = 64;
  constexpr size_t kBeam = 4;
  constexpr size_t kMaxVerify = 6;
  // A sentence that switches to English and back.
  constexpr int kSwitchCost = 1500;
  constexpr size_t kMaxSpoken = 4;
  constexpr int kNoWord = 20000;
  constexpr int kLongCost = 3000;
  const int bonus = result->typed_has_leftover ? options.leftover_bonus : 0;
  const auto add = [&](std::string value, int cost, absl::string_view typed,
                       std::string spoken = "", int spoken_cost = 0,
                       bool no_word = false) {
    TypoFound found;
    found.spoken_only = no_word;
    found.spoken = std::move(spoken);
    found.spoken_gain = result->typed_cost - (spoken_cost - bonus);
    found.cost = cost - bonus;
    found.gain = result->typed_cost - found.cost;
    if (!result->typed_has_leftover && found.gain < options.min_gain) return;
    found.value = std::move(value);
    found.slip.raw = std::string(typed);
    found.slip.kind = SlipKind::kEnglish;
    result->found.push_back(std::move(found));
  };
  const auto written = [&options](absl::string_view word) {
    return options.written ? options.written(word) : std::string(word);
  };
  if (const int whole = options.english(raw, true); whole > 0) {
    const bool brief = (raw.size() == 3 || raw.size() == 4) &&
                       options.english(raw, false) > 0;
    add(written(raw),
        brief && result->typed_has_leftover
            ? whole - options.short_english_bonus
            : whole,
        raw);
  }
  // A word written with a hyphen (wi-fi, e-mail).
  if (const size_t hyphen = raw.find('-');
      hyphen != absl::string_view::npos && hyphen > 0 &&
      hyphen + 1 < raw.size() && raw.rfind('-') == hyphen) {
    const std::string joined =
        absl::StrCat(raw.substr(0, hyphen), raw.substr(hyphen + 1));
    if (const int cost = options.english(joined, false); cost > 0) {
      add(std::string(raw), cost, raw);
    }
  }
  // Short ones are one slip away from far too many words.
  const size_t shortest = result->typed_has_leftover ? 5 : 6;
  if (raw.size() >= shortest && raw.size() <= kMaxLetters &&
      options.english(raw, false) == 0 &&
      raw.find_first_not_of("abcdefghijklmnopqrstuvwxyz") ==
          absl::string_view::npos) {
    std::vector<std::pair<int, std::string>> words;
    AddEnglishSlips(raw, options.english, [&](std::string word, int cost) {
      words.emplace_back(cost, std::move(word));
    });
    if (!words.empty()) {
      const auto& [cost, word] = *std::min_element(words.begin(), words.end());
      add(written(word), cost + options.english_slip, word);
    }
  }
  if (raw.size() <= kMinLetters || raw.size() > kMaxRaw) return;

  // The best ways to cut raw[0, end) into English words and kana runs, scored
  // roughly; the best ones for all of it are then really converted.
  struct Piece {
    size_t begin, end;
    int cost;          // of the English word, or 0
    std::string kana;  // empty for English
    int spoken_cost = 0;  // ... read letter by letter, or 0
  };
  struct Cut {
    int rough = 0;
    std::vector<Piece> pieces;
  };
  std::vector<std::vector<Cut>> cuts(raw.size() + 1);
  cuts[0].push_back({});
  const auto keep = [&](std::vector<Cut>* to, const Cut& from, Piece piece,
                        int rough) {
    if (to->size() >= kBeam && to->back().rough <= from.rough + rough) return;
    Cut cut = from;
    cut.rough += rough;
    cut.pieces.push_back(std::move(piece));
    to->insert(std::upper_bound(to->begin(), to->end(), cut,
                                [](const Cut& x, const Cut& y) {
                                  return x.rough < y.rough;
                                }),
               std::move(cut));
    if (to->size() > kBeam) to->pop_back();
  };
  for (size_t begin = 0; begin < raw.size(); ++begin) {
    if (cuts[begin].empty()) continue;
    const std::vector<Cut> from = cuts[begin];
    const bool after_english = std::any_of(
        from.begin(), from.end(), [](const Cut& c) {
          return c.pieces.empty() || c.pieces.back().kana.empty();
        });
    for (size_t end = begin + 1; end <= raw.size(); ++end) {
      const absl::string_view part = raw.substr(begin, end - begin);
      if (part.size() >= kMinLetters && part.size() <= kMaxLetters &&
          part.size() < raw.size()) {
        int cost = options.english(part, false);
        // Letters read one by one: the model says how usual they are.
        const bool spoken = options.spoken > 0 && result->typed_has_leftover &&
                            part.size() <= kMaxSpoken &&
                            (part.size() > 2 || cost > 0) &&
                            (cost <= 0 || HasNoLower(written(part))) &&
                            ParticleFollows(raw.substr(end)) &&
                            LeftoverIn(table, part);
        if (cost <= 0 && result->typed_has_leftover &&
            options.abbreviation > 0 && IsAbbreviation(raw, begin, end)) {
          // The end of a known word is not one (rl in url).
          const bool end_of_word =
              (begin > 0 &&
               options.english(raw.substr(begin - 1, end - begin + 1), false) >
                   0) ||
              (begin > 1 &&
               options.english(raw.substr(begin - 2, end - begin + 2), false) >
                   0);
          cost = end_of_word ? 0 : options.abbreviation;
        }
        if (cost > 0 || spoken) {
          // Four letters that are no word are rarely one.
          const int spoken_cost =
              spoken ? options.spoken + kSwitchCost +
                           (cost <= 0 && part.size() == kMaxSpoken ? kLongCost
                                                                   : 0)
                     : 0;
          // Not a word: only the model can say that it is one.
          cost = (cost > 0 ? cost : kNoWord) + kSwitchCost;
          for (const Cut& cut : from) {
            keep(&cuts[end], cut, {begin, end, cost, "", spoken_cost},
                 spoken ? std::min(cost, spoken_cost) : cost);
          }
        }
      }
      if (!after_english || (begin == 0 && end == raw.size())) continue;
      // n before a consonant is ん only at the end of a run.
      std::string kana = RomajiReading(table, part);
      if (kana.empty()) continue;
      const int cost = KanaCost(kana);
      for (const Cut& cut : from) {
        if (!cut.pieces.empty() && !cut.pieces.back().kana.empty()) continue;
        keep(&cuts[end], cut, {begin, end, 0, kana}, cost);
      }
    }
  }
  size_t verified = 0;
  for (const Cut& cut : cuts[raw.size()]) {
    if (++verified > kMaxVerify) break;
    int cost = 0;
    int spoken_cost = 0;
    std::string value, spoken;
    bool ok = true;
    // One abbreviation in the text.
    const bool letters =
        std::count_if(cut.pieces.begin(), cut.pieces.end(),
                      [](const Piece& p) { return p.kana.empty(); }) == 1;
    for (const Piece& piece : cut.pieces) {
      if (piece.kana.empty()) {
        cost += piece.cost;
        if (letters && piece.spoken_cost > 0) {
          spoken_cost += piece.spoken_cost;
          absl::StrAppend(&spoken, LetterNames(raw.substr(
                                       piece.begin, piece.end - piece.begin)));
        }
        const absl::string_view word =
            raw.substr(piece.begin, piece.end - piece.begin);
        // Letters that are no known word are written as abbreviations are.
        absl::StrAppend(&value, options.english(word, false) > 0
                                    ? written(word)
                                    : absl::AsciiStrToUpper(word));
        continue;
      }
      const std::optional<TypoPath>& path = convert(piece.kana);
      if (!path.has_value()) {
        ok = false;
        break;
      }
      cost += path->cost;
      spoken_cost += path->cost;
      absl::StrAppend(&spoken, piece.kana);
      std::string part_value = path->value;
      if (!value.empty()) {
        // After an English word it is not the start of a text: alone, に is
        // written 2. A particle that came out as something else is asked
        // about again after これ, which stands for the word.
        const std::string first(Utf8FirstChar(piece.kana));
        if (absl::StrContains("にはがをでとのもへや", first) &&
            !absl::StartsWith(part_value, first)) {
          constexpr absl::string_view kNoun = "これ";
          const std::optional<TypoPath>& after =
              convert(absl::StrCat(kNoun, piece.kana));
          if (after.has_value() && after->value.size() > kNoun.size() &&
              absl::StartsWith(after->value, kNoun)) {
            part_value = after->value.substr(kNoun.size());
          }
        }
      }
      absl::StrAppend(&value, part_value);
    }
    if (std::none_of(cut.pieces.begin(), cut.pieces.end(),
                     [](const Piece& p) { return p.spoken_cost > 0; }) ||
        !letters) {
      spoken.clear();
    }
    const bool no_word =
        std::any_of(cut.pieces.begin(), cut.pieces.end(),
                    [](const Piece& p) { return p.cost >= kNoWord; });
    if (ok && !(no_word && spoken.empty())) {
      add(std::move(value), cost, raw, std::move(spoken), spoken_cost, no_word);
    }
  }
}

// Nothing typed by hand converts to less than this per character.
constexpr int kMinCostPerChar = 200;
// A window conversion may differ from the whole sentence by this much.
constexpr int kWindowSlack = 1200;
// Characters of context at both sides of a change.
constexpr size_t kContextChars = 3;

}  // namespace

TypoSearchResult SearchTypos(const composer::Table& table,
                             absl::string_view raw, const TypoCostFn& cost,
                             const TypoSearchOptions& given) {
  // Longer ones take the model longer, and it is seldom the slip that costs.
  constexpr size_t kMaxDoubtful = 24;
  TypoSearchOptions options = given;
  TypoSearchResult result;
  std::map<std::string, std::optional<TypoPath>, std::less<>> memo;
  const auto convert =
      [&](absl::string_view kana) -> const std::optional<TypoPath>& {
    const auto it = memo.find(kana);
    if (it != memo.end()) return it->second;
    ++result.conversions;
    result.kana_converted += static_cast<int>(kana.size() / 3);
    std::optional<TypoPath> path = cost(kana);
    if (path.has_value() && path->cost <= 0) path.reset();
    return memo.emplace(std::string(kana), std::move(path)).first->second;
  };

  result.typed_kana = RomajiReading(table, raw);
  // てゃ is in no Japanese word: "tha" is は after an abbreviation (NTTは).
  result.typed_has_leftover = result.typed_kana.empty() ||
                              absl::StrContains(result.typed_kana, "てゃ");
  std::string typed_value;
  std::vector<absl::string_view> typed_chars;
  std::vector<size_t> bounds = {0};  // phrase starts, then the end
  if (!result.typed_has_leftover) {
    const std::optional<TypoPath>& typed = convert(result.typed_kana);
    if (!typed.has_value()) return result;
    result.typed_cost = typed->cost;
    typed_value = typed->value;
    typed_chars = Chars(result.typed_kana);
    if (options.doubtful_cost > 0 && typed_chars.size() <= kMaxDoubtful &&
        typed->cost >=
            options.doubtful_cost * static_cast<int>(typed_chars.size())) {
      options.min_gain = std::min(options.min_gain, options.doubtful_min_gain);
    }
    for (const int n : typed->phrases) {
      const size_t next = bounds.back() + static_cast<size_t>(std::max(n, 0));
      if (next < typed_chars.size() && next > bounds.back()) {
        bounds.push_back(next);
      }
    }
    bounds.push_back(typed_chars.size());
  }

  struct Rough {
    int gain;
    size_t index;
  };
  std::vector<Slip> slips = OneSlipReadings(table, raw);
  if (!options.exhaustive) {
    std::vector<std::pair<int, size_t>> order;
    order.reserve(slips.size());
    for (size_t i = 0; i < slips.size(); ++i) {
      order.push_back({KanaCost(slips[i].kana) + slips[i].penalty, i});
    }
    std::sort(order.begin(), order.end());
    if (order.size() > options.max_window) order.resize(options.max_window);
    std::vector<Slip> likely;
    likely.reserve(order.size());
    for (const auto& [unused, i] : order) likely.push_back(std::move(slips[i]));
    slips = std::move(likely);
  }
  std::vector<Rough> rough;
  for (size_t i = 0; i < slips.size(); ++i) {
    const Slip& slip = slips[i];
    if (options.exhaustive || result.typed_has_leftover) {
      const std::optional<TypoPath>& path = convert(slip.kana);
      if (!path.has_value()) continue;
      rough.push_back({result.typed_cost - path->cost - slip.penalty, i});
      continue;
    }
    const std::vector<absl::string_view> chars = Chars(slip.kana);
    // The changed part: typed_chars[a, b) became chars[a, b2).
    size_t a = 0;
    while (a < chars.size() && a < typed_chars.size() &&
           chars[a] == typed_chars[a]) {
      ++a;
    }
    size_t tail = 0;
    while (tail < chars.size() - a && tail < typed_chars.size() - a &&
           chars[chars.size() - 1 - tail] ==
               typed_chars[typed_chars.size() - 1 - tail]) {
      ++tail;
    }
    const size_t b = typed_chars.size() - tail;
    // The phrases around it, with some context.
    size_t left = 0;
    for (const size_t bound : bounds) {
      if (bound + kContextChars <= a) left = bound;
    }
    size_t right = typed_chars.size();
    for (const size_t bound : bounds) {
      if (bound >= b + kContextChars) {
        right = bound;
        break;
      }
    }
    const std::optional<TypoPath>& before =
        convert(Span(typed_chars, left, right));
    if (!before.has_value()) continue;
    const int needed = options.min_gain + slip.penalty - kWindowSlack;
    const size_t new_right = chars.size() - (typed_chars.size() - right);
    if (before->cost -
            kMinCostPerChar * static_cast<int>(new_right - left) <
        needed) {
      continue;  // already good: no change can win enough
    }
    const std::optional<TypoPath>& after =
        convert(Span(chars, left, new_right));
    if (!after.has_value()) continue;
    const int gain = before->cost - after->cost - slip.penalty;
    if (gain < options.min_gain - kWindowSlack) continue;
    rough.push_back({gain, i});
  }
  std::stable_sort(rough.begin(), rough.end(),
                   [](const Rough& x, const Rough& y) { return x.gain > y.gain; });
  if (!options.exhaustive && rough.size() > options.max_verify) {
    rough.resize(options.max_verify);
  }
  for (const Rough& r : rough) {
    Slip& slip = slips[r.index];
    const std::optional<TypoPath>& path = convert(slip.kana);
    if (!path.has_value() || path->value == typed_value) continue;
    TypoFound found;
    found.cost = path->cost;
    found.gain = result.typed_cost - path->cost - slip.penalty;
    if (!result.typed_has_leftover && found.gain < options.min_gain) continue;
    found.value = path->value;
    found.slip = std::move(slip);
    result.found.push_back(std::move(found));
  }
  if (options.english) {
    AddEnglish(table, raw, options, convert, &result);
  }
  std::stable_sort(result.found.begin(), result.found.end(),
                   [](const TypoFound& x, const TypoFound& y) {
                     return x.gain > y.gain;
                   });
  // The likeliest abbreviation stays: what the model says of it counts.
  auto letters = result.found.end();
  for (auto it = result.found.begin(); it != result.found.end(); ++it) {
    if (!it->spoken.empty() && (letters == result.found.end() ||
                                it->spoken_gain > letters->spoken_gain)) {
      letters = it;
    }
  }
  if (letters != result.found.end()) {
    std::for_each(result.found.begin(), result.found.end(), [&](TypoFound& f) {
      if (&f != &*letters) f.spoken.clear();
    });
    if (static_cast<size_t>(letters - result.found.begin()) >=
        options.max_results) {
      std::iter_swap(letters, result.found.begin() + options.max_results - 1);
    }
  }
  if (result.found.size() > options.max_results) {
    result.found.resize(options.max_results);
  }
  std::erase_if(result.found, [](const TypoFound& f) {
    return f.spoken_only && f.spoken.empty();
  });
  return result;
}

}  // namespace mozc::prediction
