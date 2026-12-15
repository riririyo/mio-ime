// Copyright 2026 sakiyomi contributors (BSD-3-Clause, same terms as Mozc).
//
// sakiyomi: 月末まとめ (monthly recap, "Spotify Wrapped" for typing).
//
// Only aggregates are kept: the number of characters typed, characters per
// application, how often the most used words and phrases were typed (a short
// list; nothing longer than a phrase, never a sentence), and how many keys the
// gray text / next-word list saved. Text from password, private and incognito
// input, and from applications on the typing-history exclusion list, is not
// counted at all. Everything stays on this PC; the files are sealed like the
// typing history (typing_history_crypto.h).
//
// Files in the user profile folder: monthly_recap.dat (this month so far) and
// monthly_recap_prev.dat (the month that just ended, for the recap window).
// When the first commit of a new month comes in, the old month is moved to
// the prev file and a small window "今月のまとめができました" is shown once.

#ifndef MOZC_SESSION_MONTHLY_RECAP_H_
#define MOZC_SESSION_MONTHLY_RECAP_H_

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "absl/strings/string_view.h"

namespace mozc {
namespace session {

// The pure part (no globals, no files): unit tested on Linux.
class RecapData {
 public:
  // At most this many words / phrases are counted in memory.
  static constexpr size_t kMaxTrackedWords = 3000;
  // At most this many are written to the file (the top ones).
  static constexpr size_t kSavedWords = 100;
  static constexpr size_t kSavedPhrases = 60;
  static constexpr size_t kMaxApps = 40;
  // A word / phrase must have been typed this often to be listed at all.
  static constexpr int kMinWordCount = 2;

  const std::string& month() const { return month_; }  // "2026-12"
  void set_month(const std::string& month) { month_ = month; }

  // Counts committed text typed in |app|. Words (runs of kanji, katakana or
  // letters) and short phrases (pieces between punctuation, 3 to 14
  // characters) are tallied; longer text only adds to the character count.
  void AddCommit(absl::string_view value, absl::string_view app);
  void AddKeysSaved(int64_t keys) { keys_saved_ += keys > 0 ? keys : 0; }
  void AddNextWordPick() { ++next_word_picks_; }

  int64_t chars() const { return chars_; }
  int64_t keys_saved() const { return keys_saved_; }
  int64_t next_word_picks() const { return next_word_picks_; }
  bool notified() const { return notified_; }
  void set_notified(bool notified) { notified_ = notified; }
  bool empty() const { return chars_ == 0 && keys_saved_ == 0; }

  using Counted = std::pair<std::string, int64_t>;
  // Most used first (ties: the shorter, then alphabetical order).
  std::vector<Counted> TopWords(size_t n) const;
  // Phrases (口ぐせ): only those typed at least |min_count| times.
  std::vector<Counted> TopPhrases(size_t n, int min_count = 3) const;
  std::vector<Counted> TopApps(size_t n) const;

  // "文庫本" fun conversion: one paperback is about 100,000 characters.
  static double Paperbacks(int64_t chars) { return chars / 100000.0; }

  // File format (UTF-8 text, tab separated, escaped like the typing history):
  //   month<TAB>2026-12   chars<TAB>n   keys<TAB>n   picks<TAB>n
  //   notified<TAB>0|1    app<TAB>name<TAB>chars
  //   word<TAB>text<TAB>count   phrase<TAB>text<TAB>count
  std::string Serialize() const;
  static RecapData Parse(absl::string_view data);

  // The tokens of |value| (exposed for tests).
  static void Tokenize(absl::string_view value,
                       std::vector<std::string>* words,
                       std::vector<std::string>* phrases);

 private:
  void Prune(std::map<std::string, int64_t>* counts);

  std::string month_;
  int64_t chars_ = 0;
  int64_t keys_saved_ = 0;
  int64_t next_word_picks_ = 0;
  bool notified_ = false;
  std::map<std::string, int64_t> apps_;
  std::map<std::string, int64_t> words_;
  std::map<std::string, int64_t> phrases_;
};

// The process-wide recap of the IME server. Thread safe and cheap: memory
// only, the file is rewritten at most every 30 seconds.
class MonthlyRecap {
 public:
  MonthlyRecap() = delete;

  // Applies the setting (call before Record*). Off: memory cleared and files
  // deleted. On (first time): the files are read.
  static void Apply(bool enabled, absl::string_view exclude_apps);

  // |app| is the executable name. Masked (password / private) input must not
  // be passed. No-op while off or for an excluded application.
  static void RecordCommit(absl::string_view value, absl::string_view app);
  static void RecordKeysSaved(int64_t keys);
  static void RecordNextWordPick(int64_t keys_saved);

  // Deletes everything (memory and both files): "まとめに使ったデータを消す".
  static void DeleteAll();

  // Reads the decrypted recap text: the month in progress, or the finished
  // previous month. Returns false when there is none. Used by the window.
  static bool ReadStored(bool previous, std::string* text);
  static void DeleteFiles();

  static std::string FilePath(bool previous);
  static constexpr absl::string_view kFileName = "monthly_recap.dat";
  static constexpr absl::string_view kPrevFileName = "monthly_recap_prev.dat";

  // Tests: replace the clock ("YYYY-MM" for now), the "show the recap" action
  // and write the file right away.
  static void SetMonthForTesting(std::function<std::string()> month);
  static void SetNoticeForTesting(std::function<void()> notice);
  static void FlushForTest();
  static void ResetForTest();
};

}  // namespace session
}  // namespace mozc

#endif  // MOZC_SESSION_MONTHLY_RECAP_H_
