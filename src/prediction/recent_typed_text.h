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


// sakiyomi: the recent typed text kept by モジレコ (typing history), as topic
// evidence.
//
// モジレコ (session/typing_history) publishes here, in RAM, a copy of the
// newest pieces of text the user committed (typed, not deleted; never
// masked password text, never apps on its exclusion list, never text from
// private / incognito / 標準変換 / no-history fields). The converter reads
// it to tell what the user has been writing about:
//
//   * every piece of the last 30 minutes, and
//   * the newest 1000 characters even when they are older than that.
//
// When モジレコ is off the copy is empty and the converter uses only the
// short-term TopicMemory and the text of the field, as before. Nothing here
// is written to disk.
//
// Depends only on the C++ standard library and absl::string_view so that it
// is easy to test.

#ifndef MOZC_PREDICTION_RECENT_TYPED_TEXT_H_
#define MOZC_PREDICTION_RECENT_TYPED_TEXT_H_

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "absl/strings/string_view.h"

namespace mozc::prediction {

class RecentTypedText {
 public:
  struct Piece {
    int64_t time_ms = 0;  // when it was last typed (Unix time, milliseconds)
    std::string app;      // executable name as モジレコ keeps it
    std::string text;     // UTF-8
  };

  // Every piece of this age or younger counts...
  static constexpr int64_t kRecentMs = 30 * 60 * 1000;
  // ...and so do the newest this many characters, however old.
  static constexpr size_t kMinChars = 1000;
  // At most this many characters are kept (the newest).
  static constexpr size_t kMaxChars = 4000;
  static constexpr size_t kMaxPieces = 400;

  // Weight of a word of a piece typed `age_ms` ago in the same application:
  // 0.95 just now, halving every kRecentHalfLifeMs (0.65 at 30 minutes);
  // older than 30 minutes (only within the newest kMinChars characters)
  // 0.6, halving every day, never below 0.3. Another application counts
  // kOtherAppFactor of that.
  static constexpr double kRecentWeight = 0.95;
  static constexpr int64_t kRecentHalfLifeMs = 55 * 60 * 1000;
  static constexpr double kOldWeight = 0.6;
  static constexpr int64_t kOldHalfLifeMs = 24 * 60 * 60 * 1000;
  static constexpr double kOldFloor = 0.3;
  static constexpr double kOtherAppFactor = 0.6;
  static double PieceWeight(int64_t age_ms, bool same_app);

  RecentTypedText() = default;
  RecentTypedText(const RecentTypedText&) = delete;
  RecentTypedText& operator=(const RecentTypedText&) = delete;

  static RecentTypedText& Global();

  // Replaces the copy (`pieces` oldest first). The newest kMaxChars
  // characters / kMaxPieces pieces are kept. Runs of "＊" (masked text) are
  // dropped. A piece older than `retention_ms` (モジレコ's own retention;
  // 0 = no limit) is never used.
  void Replace(std::vector<Piece> pieces, int64_t retention_ms = 0);
  // モジレコ is off: forgets everything.
  void Disable();
  bool enabled() const;
  bool empty() const;

  // モジレコ's list of applications to leave out ("keepass.exe, 1password").
  // `matcher` tells whether an application is on such a list. Nothing is
  // read or used while typing in one of them.
  using ExcludeMatcher = bool (*)(absl::string_view app,
                                  absl::string_view exclude_apps);
  void SetExcludedApps(absl::string_view exclude_apps, ExcludeMatcher matcher);
  bool IsExcludedApp(absl::string_view app) const;

  // The content words (TopicMemory::ExtractWords) of the pieces in the
  // window as seen at `now_ms` while typing in `app`, with their weight in
  // [0, 1]; a word typed several times counts 1 - Π(1 - w). Strongest
  // first, at most `limit`. Empty in an excluded application.
  std::vector<std::pair<std::string, double>> WeightedWords(
      int64_t now_ms, absl::string_view app, size_t limit) const;

  // The newest text typed in `app` within the last kRecentMs, at most
  // `max_chars` characters, oldest first; pieces are joined with "\n".
  // What the field already shows (`field_text`, the text before the
  // cursor) is cut from its end so that it does not come twice. Empty in an
  // excluded application or when `app` is empty.
  std::string RecentText(int64_t now_ms, absl::string_view app,
                         size_t max_chars,
                         absl::string_view field_text) const;

  // The topic words of `text`: TopicMemory::ExtractWords, without the names
  // before さん / くん / ちゃん / 様 (小川さん, 田中様; not 仕様): a name says who,
  // not what about, and names of one cluster would swap other names.
  static std::vector<std::string> TopicWords(absl::string_view text);

  // "C:\\Apps\\Slack.EXE " -> "slack.exe"
  static std::string NormalizeApp(absl::string_view app);

  void ClearForTest();

 private:
  struct Stored {
    int64_t time_ms = 0;
    std::string app;  // normalized
    std::string text;
    size_t chars = 0;
    std::vector<std::string> words;
  };

  mutable std::mutex mutex_;
  bool enabled_ = false;
  int64_t retention_ms_ = 0;
  std::vector<Stored> pieces_;  // oldest first
  std::string exclude_apps_;
  ExcludeMatcher matcher_ = nullptr;
};

}  // namespace mozc::prediction

#endif  // MOZC_PREDICTION_RECENT_TYPED_TEXT_H_
