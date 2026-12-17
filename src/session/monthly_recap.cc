// Copyright 2026 sakiyomi contributors (BSD-3-Clause, same terms as Mozc).

#include "session/monthly_recap.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <iterator>
#include <map>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "absl/strings/match.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/string_view.h"
#include "absl/time/clock.h"
#include "absl/time/time.h"
#include "base/clock.h"
#include "base/const.h"
#include "base/file_util.h"
#include "base/process.h"
#include "base/system_util.h"
#include "session/typing_history.h"
#include "session/typing_history_crypto.h"

namespace mozc {
namespace session {
namespace {

std::vector<char32_t> DecodeUtf8(absl::string_view s) {
  std::vector<char32_t> out;
  size_t i = 0;
  while (i < s.size()) {
    const unsigned char c = static_cast<unsigned char>(s[i]);
    char32_t cp = 0;
    size_t len = 1;
    if (c < 0x80) {
      cp = c;
    } else if ((c & 0xE0) == 0xC0) {
      cp = c & 0x1F;
      len = 2;
    } else if ((c & 0xF0) == 0xE0) {
      cp = c & 0x0F;
      len = 3;
    } else if ((c & 0xF8) == 0xF0) {
      cp = c & 0x07;
      len = 4;
    } else {
      ++i;
      continue;
    }
    if (i + len > s.size()) break;
    for (size_t k = 1; k < len; ++k) {
      cp = (cp << 6) | (static_cast<unsigned char>(s[i + k]) & 0x3F);
    }
    out.push_back(cp);
    i += len;
  }
  return out;
}

void AppendUtf8(char32_t cp, std::string* out) {
  if (cp < 0x80) {
    out->push_back(static_cast<char>(cp));
  } else if (cp < 0x800) {
    out->push_back(static_cast<char>(0xC0 | (cp >> 6)));
    out->push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  } else if (cp < 0x10000) {
    out->push_back(static_cast<char>(0xE0 | (cp >> 12)));
    out->push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
    out->push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  } else {
    out->push_back(static_cast<char>(0xF0 | (cp >> 18)));
    out->push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
    out->push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
    out->push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  }
}

std::string Encode(const std::vector<char32_t>& cps, size_t begin,
                   size_t end) {
  std::string out;
  for (size_t i = begin; i < end; ++i) AppendUtf8(cps[i], &out);
  return out;
}

enum class Kind { kOther, kKanji, kKatakana, kLatin, kPunct };

Kind KindOf(char32_t c) {
  if ((c >= 0x4E00 && c <= 0x9FFF) || (c >= 0x3400 && c <= 0x4DBF) ||
      c == 0x3005) {
    return Kind::kKanji;
  }
  if ((c >= 0x30A1 && c <= 0x30FA) || c == 0x30FC) {
    return Kind::kKatakana;
  }
  if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
      (c >= 0xFF21 && c <= 0xFF3A) || (c >= 0xFF41 && c <= 0xFF5A)) {
    return Kind::kLatin;
  }
  switch (c) {
    case ' ': case '\t': case '\n': case '\r': case 0x3000:
    case 0x3001: case 0x3002: case 0xFF0C: case 0xFF0E: case 0xFF01:
    case 0xFF1F: case '!': case '?': case ',': case '.': case ';': case ':':
    case 0xFF1B: case 0xFF1A: case 0x300C: case 0x300D: case 0x300E:
    case 0x300F: case 0xFF08: case 0xFF09: case '(': case ')': case '"':
    case '\'': case 0x201C: case 0x201D: case 0x30FB: case 0x2026:
      return Kind::kPunct;
    default:
      return Kind::kOther;
  }
}

bool IsSpace(char32_t c) {
  return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == 0x3000;
}

std::string Escape(absl::string_view s) {
  std::string out;
  for (const char c : s) {
    switch (c) {
      case '\\': out += "\\\\"; break;
      case '\t': out += "\\t"; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      default: out += c;
    }
  }
  return out;
}

std::string Unescape(absl::string_view s) {
  std::string out;
  for (size_t i = 0; i < s.size(); ++i) {
    if (s[i] != '\\' || i + 1 >= s.size()) {
      out += s[i];
      continue;
    }
    const char n = s[++i];
    out += n == 't' ? '\t' : n == 'n' ? '\n' : n == 'r' ? '\r' : n;
  }
  return out;
}

std::vector<absl::string_view> SplitTabs(absl::string_view line) {
  std::vector<absl::string_view> f;
  while (true) {
    const size_t tab = line.find('\t');
    f.push_back(line.substr(0, tab));
    if (tab == absl::string_view::npos) break;
    line.remove_prefix(tab + 1);
  }
  return f;
}

std::vector<RecapData::Counted> Top(
    const std::map<std::string, int64_t>& counts, size_t n, int min_count) {
  std::vector<RecapData::Counted> v;
  for (const auto& [text, count] : counts) {
    if (count >= min_count) v.emplace_back(text, count);
  }
  std::sort(v.begin(), v.end(),
            [](const RecapData::Counted& a, const RecapData::Counted& b) {
              if (a.second != b.second) return a.second > b.second;
              if (a.first.size() != b.first.size()) {
                return a.first.size() < b.first.size();
              }
              return a.first < b.first;
            });
  if (v.size() > n) v.resize(n);
  return v;
}

}  // namespace

// ---- RecapData ----

// static
void RecapData::Tokenize(absl::string_view value,
                         std::vector<std::string>* words,
                         std::vector<std::string>* phrases) {
  const std::vector<char32_t> cps = DecodeUtf8(value);
  // Phrases: pieces between punctuation / spaces.
  size_t start = 0;
  for (size_t i = 0; i <= cps.size(); ++i) {
    if (i == cps.size() || KindOf(cps[i]) == Kind::kPunct) {
      const size_t len = i - start;
      if (len >= 3 && len <= 14) phrases->push_back(Encode(cps, start, i));
      start = i + 1;
    }
  }
  // Words: runs of kanji (2-8), katakana (3-12) or letters (3-20).
  size_t i = 0;
  while (i < cps.size()) {
    const Kind kind = KindOf(cps[i]);
    if (kind != Kind::kKanji && kind != Kind::kKatakana &&
        kind != Kind::kLatin) {
      ++i;
      continue;
    }
    size_t j = i;
    while (j < cps.size() && KindOf(cps[j]) == kind) ++j;
    const size_t len = j - i;
    const size_t min_len = kind == Kind::kKanji ? 2 : 3;
    const size_t max_len = kind == Kind::kKanji ? 8
                           : kind == Kind::kKatakana ? 12 : 20;
    if (len >= min_len && len <= max_len) {
      std::string word = Encode(cps, i, j);
      if (kind == Kind::kLatin) {
        for (char& ch : word) {
          if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
        }
      }
      words->push_back(std::move(word));
    }
    i = j;
  }
}

void RecapData::Prune(std::map<std::string, int64_t>* counts) {
  if (counts->size() <= kMaxTrackedWords) return;
  // Forget the words that were typed once; if that is not enough, the least
  // used half.
  for (auto it = counts->begin(); it != counts->end();) {
    it = it->second <= 1 ? counts->erase(it) : std::next(it);
  }
  if (counts->size() > kMaxTrackedWords) {
    const std::vector<Counted> keep = Top(*counts, kMaxTrackedWords / 2, 0);
    counts->clear();
    for (const Counted& c : keep) (*counts)[c.first] = c.second;
  }
}

void RecapData::AddCommit(absl::string_view value, absl::string_view app) {
  if (value.empty()) return;
  int64_t n = 0;
  for (const char32_t c : DecodeUtf8(value)) {
    if (!IsSpace(c)) ++n;
  }
  if (n == 0) return;
  chars_ += n;
  if (const std::string clean = TypingHistoryLog::CleanAppName(app);
      !clean.empty()) {
    apps_[clean] += n;
    if (apps_.size() > kMaxApps) {
      // Drop the smallest.
      auto smallest = apps_.begin();
      for (auto it = apps_.begin(); it != apps_.end(); ++it) {
        if (it->second < smallest->second) smallest = it;
      }
      apps_.erase(smallest);
    }
  }
  std::vector<std::string> words, phrases;
  Tokenize(value, &words, &phrases);
  for (const std::string& w : words) ++words_[w];
  for (const std::string& p : phrases) ++phrases_[p];
  Prune(&words_);
  Prune(&phrases_);
}

std::vector<RecapData::Counted> RecapData::TopWords(size_t n) const {
  return Top(words_, n, kMinWordCount);
}

std::vector<RecapData::Counted> RecapData::TopPhrases(size_t n,
                                                      int min_count) const {
  return Top(phrases_, n, min_count);
}

std::vector<RecapData::Counted> RecapData::TopApps(size_t n) const {
  return Top(apps_, n, 1);
}

std::string RecapData::Serialize() const {
  std::string out = "# sakiyomi: monthly recap (aggregates only)\n";
  absl::StrAppend(&out, "month\t", month_, "\n", "chars\t", chars_, "\n",
                  "keys\t", keys_saved_, "\n", "picks\t", next_word_picks_,
                  "\n", "notified\t", notified_ ? 1 : 0, "\n");
  for (const Counted& a : TopApps(kMaxApps)) {
    absl::StrAppend(&out, "app\t", Escape(a.first), "\t", a.second, "\n");
  }
  for (const Counted& w : TopWords(kSavedWords)) {
    absl::StrAppend(&out, "word\t", Escape(w.first), "\t", w.second, "\n");
  }
  for (const Counted& p : TopPhrases(kSavedPhrases, 2)) {
    absl::StrAppend(&out, "phrase\t", Escape(p.first), "\t", p.second, "\n");
  }
  return out;
}

// static
RecapData RecapData::Parse(absl::string_view data) {
  RecapData r;
  while (!data.empty()) {
    const size_t eol = data.find('\n');
    absl::string_view line = data.substr(0, eol);
    data.remove_prefix(eol == absl::string_view::npos ? data.size() : eol + 1);
    if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
    if (line.empty() || line.front() == '#') continue;
    const std::vector<absl::string_view> f = SplitTabs(line);
    const auto num = [](absl::string_view s) {
      return static_cast<int64_t>(std::atoll(std::string(s).c_str()));
    };
    if (f.size() == 2 && f[0] == "month") {
      r.month_ = std::string(f[1]);
    } else if (f.size() == 2 && f[0] == "chars") {
      r.chars_ = std::max<int64_t>(0, num(f[1]));
    } else if (f.size() == 2 && f[0] == "keys") {
      r.keys_saved_ = std::max<int64_t>(0, num(f[1]));
    } else if (f.size() == 2 && f[0] == "picks") {
      r.next_word_picks_ = std::max<int64_t>(0, num(f[1]));
    } else if (f.size() == 2 && f[0] == "notified") {
      r.notified_ = num(f[1]) != 0;
    } else if (f.size() == 3 && num(f[2]) > 0 && !f[1].empty()) {
      if (f[0] == "app") {
        // Garbled names from older builds are dropped.
        const std::string app = TypingHistoryLog::CleanAppName(Unescape(f[1]));
        if (!app.empty()) r.apps_[app] += num(f[2]);
      }
      if (f[0] == "word") r.words_[Unescape(f[1])] = num(f[2]);
      if (f[0] == "phrase") r.phrases_[Unescape(f[1])] = num(f[2]);
    }
  }
  return r;
}

// static
std::string RecapData::SerializeMany(const std::vector<RecapData>& months) {
  std::string out;
  for (const RecapData& m : months) {
    if (!out.empty()) out += "===\n";
    out += m.Serialize();
  }
  return out;
}

// static
std::vector<RecapData> RecapData::ParseMany(absl::string_view data) {
  std::vector<RecapData> result;
  while (!data.empty()) {
    size_t sep = data.find("\n===\n");
    absl::string_view part;
    if (absl::StartsWith(data, "===\n")) {
      data.remove_prefix(4);
      continue;
    }
    if (sep == absl::string_view::npos) {
      part = data;
      data = absl::string_view();
    } else {
      part = data.substr(0, sep + 1);
      data.remove_prefix(sep + 5);
    }
    RecapData r = Parse(part);
    if (!r.month().empty()) result.push_back(std::move(r));
  }
  return result;
}

// static
std::vector<RecapData> RecapData::MergeMonths(
    const std::vector<RecapData>& months, size_t keep) {
  std::vector<RecapData> result;
  for (const RecapData& m : months) {
    if (m.month().empty() || m.empty()) continue;
    bool seen = false;
    for (const RecapData& r : result) {
      if (r.month() == m.month()) seen = true;
    }
    if (!seen) result.push_back(m);
  }
  // "2026-12" sorts like a date.
  std::stable_sort(result.begin(), result.end(),
                   [](const RecapData& a, const RecapData& b) {
                     return a.month() > b.month();
                   });
  if (result.size() > keep) result.resize(keep);
  return result;
}

RecapData::Comparison RecapData::CompareWith(const RecapData& before) const {
  Comparison c;
  c.chars_diff = chars_ - before.chars_;
  if (before.chars_ > 0) {
    c.has_percent = true;
    const double change =
        100.0 * static_cast<double>(c.chars_diff) / before.chars_;
    c.percent = static_cast<int>(change < 0 ? change - 0.5 : change + 0.5);
  }
  const auto share = [](int64_t part, int64_t total) {
    return total <= 0 ? 0
                      : static_cast<int>(100.0 * part / total + 0.5);
  };
  for (const Counted& a : TopApps(5)) {
    AppShare s;
    s.app = a.first;
    s.now_percent = share(a.second, chars_);
    const auto it = before.apps_.find(a.first);
    s.before_percent =
        it == before.apps_.end() ? 0 : share(it->second, before.chars_);
    c.apps.push_back(std::move(s));
  }
  std::vector<std::string> old_top;
  for (const Counted& w : before.TopWords(kListedWords)) {
    old_top.push_back(w.first);
  }
  for (const Counted& w : TopWords(kListedWords)) {
    if (std::find(old_top.begin(), old_top.end(), w.first) == old_top.end()) {
      c.new_words.push_back(w.first);
    }
  }
  return c;
}

// ---- MonthlyRecap (process-wide) ----

namespace {

constexpr int64_t kWriteIntervalMs = 30 * 1000;

std::string CurrentMonthNow() {
  return absl::FormatTime("%Y-%m", absl::Now(), Clock::GetTimeZone());
}

struct State {
  std::mutex mu;
  RecapData data;
  bool enabled = false;
  bool applied_once = false;
  bool dirty = false;
  int64_t last_write_ms = 0;
  std::string exclude_apps;
  std::function<std::string()> month_fn = CurrentMonthNow;
  std::function<void()> notice_fn = [] {
#ifdef _WIN32
    // The small "先月のまとめができました" window (Qt, in mozc_tool).
    // kMozcTool is "mozc_tool.exe": CreateProcess needs the full file name.
    Process::SpawnMozcProcess(kMozcTool, "--mode=monthly_recap_toast");
#endif  // _WIN32
  };
};

State& S() {
  static State* state = new State();
  return *state;
}

int64_t NowMs() { return absl::ToUnixMillis(absl::Now()); }

void WriteSealed(const std::string& path, const std::string& text) {
  std::string sealed;
  if (!SealTypingHistory(text, &sealed)) return;
  const std::string tmp = path + ".tmp";
  if (!FileUtil::SetContents(tmp, sealed).ok()) return;
  if (!FileUtil::AtomicRename(tmp, path).ok()) {
    FileUtil::UnlinkIfExists(tmp).IgnoreError();
  }
}

void WriteFile(bool previous, const RecapData& data) {
  WriteSealed(MonthlyRecap::FilePath(previous), data.Serialize());
}

bool ReadFileData(bool previous, RecapData* data);

std::vector<RecapData> ReadArchive() {
  const auto sealed = FileUtil::GetContents(MonthlyRecap::ArchivePath());
  std::string text;
  if (!sealed.ok() || !OpenTypingHistory(*sealed, &text)) return {};
  return RecapData::ParseMany(text);
}

// Adds a finished month (and the previous-month file, which older versions
// wrote without an archive) to the archive.
void ArchiveMonth(const RecapData& finished) {
  std::vector<RecapData> months = {finished};
  RecapData prev;
  if (ReadFileData(/*previous=*/true, &prev)) months.push_back(prev);
  for (RecapData& m : ReadArchive()) months.push_back(std::move(m));
  WriteSealed(MonthlyRecap::ArchivePath(),
              RecapData::SerializeMany(RecapData::MergeMonths(
                  months, MonthlyRecap::kKeptMonths)));
}

bool ReadFileData(bool previous, RecapData* data) {
  std::string text;
  if (!MonthlyRecap::ReadStored(previous, &text)) return false;
  *data = RecapData::Parse(text);
  return true;
}

// Moves a finished month to the "prev" file. Returns true when the recap
// should be announced. Called with the lock held.
bool RolloverLocked(State& s, const std::string& month) {
  bool announce = false;
  // Every finished month that has anything in it gets its recap, however
  // little was typed (the owner's decision, round 12; it was 200 characters).
  if (!s.data.month().empty() && s.data.month() != month && !s.data.empty()) {
    RecapData finished = s.data;
    finished.set_notified(true);
    ArchiveMonth(finished);
    WriteFile(/*previous=*/true, finished);
    announce = true;
  }
  s.data = RecapData();
  s.data.set_month(month);
  s.dirty = true;
  return announce;
}

// Brings the data to |month|. Returns true when the recap must be announced.
bool EnsureMonthLocked(State& s) {
  const std::string month = s.month_fn();
  if (s.data.month() == month) return false;
  return RolloverLocked(s, month);
}

void MaybeWriteLocked(State& s, bool force) {
  if (!s.dirty) return;
  const int64_t now = NowMs();
  if (!force && now - s.last_write_ms < kWriteIntervalMs) return;
  s.last_write_ms = now;
  s.dirty = false;
  WriteFile(/*previous=*/false, s.data);
}

}  // namespace

// static
std::string MonthlyRecap::FilePath(bool previous) {
  return FileUtil::JoinPath(SystemUtil::GetUserProfileDirectory(),
                            previous ? kPrevFileName : kFileName);
}

// static
std::string MonthlyRecap::ArchivePath() {
  return FileUtil::JoinPath(SystemUtil::GetUserProfileDirectory(),
                            kArchiveFileName);
}

// static
std::vector<RecapData> MonthlyRecap::StoredMonths() {
  std::vector<RecapData> months;
  RecapData data;
  if (ReadFileData(/*previous=*/false, &data)) months.push_back(data);
  if (ReadFileData(/*previous=*/true, &data)) months.push_back(data);
  for (RecapData& m : ReadArchive()) months.push_back(std::move(m));
  return RecapData::MergeMonths(months, kKeptMonths + 1);
}

// static
bool MonthlyRecap::ReadStored(bool previous, std::string* text) {
  const auto sealed = FileUtil::GetContents(FilePath(previous));
  if (!sealed.ok()) return false;
  return OpenTypingHistory(*sealed, text);
}

// static
void MonthlyRecap::DeleteFiles() {
  FileUtil::UnlinkIfExists(FilePath(false)).IgnoreError();
  FileUtil::UnlinkIfExists(FilePath(true)).IgnoreError();
  FileUtil::UnlinkIfExists(ArchivePath()).IgnoreError();
}

// static
void MonthlyRecap::Apply(bool enabled, absl::string_view exclude_apps) {
  bool announce = false;
  {
    State& s = S();
    std::lock_guard<std::mutex> lock(s.mu);
    s.exclude_apps = std::string(exclude_apps);
    if (s.applied_once && enabled == s.enabled) return;
    s.applied_once = true;
    s.enabled = enabled;
    if (!enabled) {
      s.data = RecapData();
      s.dirty = false;
      DeleteFiles();
      return;
    }
    RecapData stored;
    if (ReadFileData(false, &stored)) s.data = stored;
    announce = EnsureMonthLocked(s);
    MaybeWriteLocked(s, true);
  }
  if (announce) S().notice_fn();
}

// static
void MonthlyRecap::RecordCommit(absl::string_view value,
                                absl::string_view app) {
  bool announce = false;
  {
    State& s = S();
    std::lock_guard<std::mutex> lock(s.mu);
    if (!s.enabled) return;
    if (TypingHistoryLog::IsExcluded(app, s.exclude_apps)) return;
    announce = EnsureMonthLocked(s);
    s.data.AddCommit(value, app);
    s.dirty = true;
    MaybeWriteLocked(s, announce);
  }
  if (announce) S().notice_fn();
}

// static
void MonthlyRecap::RecordKeysSaved(int64_t keys) {
  State& s = S();
  std::lock_guard<std::mutex> lock(s.mu);
  if (!s.enabled || keys <= 0) return;
  EnsureMonthLocked(s);
  s.data.AddKeysSaved(keys);
  s.dirty = true;
  MaybeWriteLocked(s, false);
}

// static
void MonthlyRecap::RecordNextWordPick(int64_t keys_saved) {
  State& s = S();
  std::lock_guard<std::mutex> lock(s.mu);
  if (!s.enabled) return;
  EnsureMonthLocked(s);
  s.data.AddNextWordPick();
  s.data.AddKeysSaved(keys_saved);
  s.dirty = true;
  MaybeWriteLocked(s, false);
}

// static
void MonthlyRecap::CheckMonthEnd() {
  bool announce = false;
  {
    State& s = S();
    std::lock_guard<std::mutex> lock(s.mu);
    if (!s.enabled) return;
    announce = EnsureMonthLocked(s);
    MaybeWriteLocked(s, announce);
  }
  if (announce) S().notice_fn();
}

// static
void MonthlyRecap::DeleteAll() {
  State& s = S();
  std::lock_guard<std::mutex> lock(s.mu);
  s.data = RecapData();
  s.data.set_month(s.month_fn());
  s.dirty = false;
  DeleteFiles();
}

// static
void MonthlyRecap::SetMonthForTesting(std::function<std::string()> month) {
  State& s = S();
  std::lock_guard<std::mutex> lock(s.mu);
  s.month_fn = month ? std::move(month) : std::function<std::string()>(CurrentMonthNow);
}

// static
void MonthlyRecap::SetNoticeForTesting(std::function<void()> notice) {
  State& s = S();
  std::lock_guard<std::mutex> lock(s.mu);
  s.notice_fn = std::move(notice);
}

// static
void MonthlyRecap::FlushForTest() {
  State& s = S();
  std::lock_guard<std::mutex> lock(s.mu);
  MaybeWriteLocked(s, true);
}

// static
void MonthlyRecap::ResetForTest() {
  State& s = S();
  std::lock_guard<std::mutex> lock(s.mu);
  s.data = RecapData();
  s.enabled = false;
  s.applied_once = false;
  s.dirty = false;
  s.exclude_apps.clear();
  s.month_fn = CurrentMonthNow;
}

}  // namespace session
}  // namespace mozc
