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
// the prev file and a small window "先月のまとめができました" is shown once.
// Finished months are also kept in monthly_recap_archive.dat (the last
// kKeptMonths months, aggregates only) so the window can compare a month with
// the one before it (月ごとの比較).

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

  // Several months in one text (the archive): each month as Serialize(),
  // separated by a line "===".
  static std::string SerializeMany(const std::vector<RecapData>& months);
  static std::vector<RecapData> ParseMany(absl::string_view data);
  // Newest month first, one entry per month (the first one given wins),
  // empty months and months without a name left out, at most |keep|.
  static std::vector<RecapData> MergeMonths(
      const std::vector<RecapData>& months, size_t keep);

  // 月ごとの比較: this month against |before| (an earlier month).
  static constexpr size_t kListedWords = 12;
  struct AppShare {
    std::string app;
    int now_percent = 0;
    int before_percent = 0;  // 0 when the app was not used then
  };
  struct Comparison {
    int64_t chars_diff = 0;
    bool has_percent = false;  // false when |before| had no characters
    int percent = 0;           // change of the characters, rounded
    std::vector<AppShare> apps;           // this month's top 5 apps
    std::vector<std::string> new_words;   // in this month's top kListedWords
                                          // but not in |before|'s
  };
  Comparison CompareWith(const RecapData& before) const;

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

  // Checks the clock: when the month has ended, the finished month is moved
  // and its recap is ready to be announced. The server calls this on its
  // regular cleanup (every few minutes). No-op while off.
  static void CheckMonthEnd();

  // True once for each finished month: the notice "先月のまとめができました"
  // is to be opened now. As with the tour (first_run_welcome.h), the server
  // cannot open it itself. Remembered in the file, so a month that ended just
  // before the PC was turned off is announced afterwards.
  static bool TakeNotice();

  // Deletes everything (memory and both files): "まとめに使ったデータを消す".
  static void DeleteAll();

  // Reads the decrypted recap text: the month in progress, or the finished
  // previous month. Returns false when there is none. Used by the window.
  static bool ReadStored(bool previous, std::string* text);
  static void DeleteFiles();
  // Every stored month (this month so far, the previous month and the
  // archive), newest first. Used by the window.
  static std::vector<RecapData> StoredMonths();
  // How many finished months are kept for the comparison (one year).
  static constexpr size_t kKeptMonths = 12;
  static std::string ArchivePath();
  static constexpr absl::string_view kArchiveFileName =
      "monthly_recap_archive.dat";

  static std::string FilePath(bool previous);
  static constexpr absl::string_view kFileName = "monthly_recap.dat";
  static constexpr absl::string_view kPrevFileName = "monthly_recap_prev.dat";

  // Tests: replace the clock ("YYYY-MM" for now), and write the file right
  // away.
  static void SetMonthForTesting(std::function<std::string()> month);
  static void FlushForTest();
  static void ResetForTest();
};

}  // namespace session
}  // namespace mozc

#endif  // MOZC_SESSION_MONTHLY_RECAP_H_
