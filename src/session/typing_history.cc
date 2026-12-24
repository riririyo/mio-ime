// Copyright 2026 sakiyomi contributors (BSD-3-Clause, same terms as Mozc).

#include "session/typing_history.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "absl/strings/str_cat.h"
#include "absl/strings/string_view.h"
#include "absl/time/time.h"
#include "base/clock.h"
#include "base/file_util.h"
#include "base/system_util.h"
#include "base/util.h"
#include "prediction/recent_typed_text.h"
#include "session/typing_history_crypto.h"

namespace mozc {
namespace session {
namespace {

constexpr absl::string_view kMaskChar = "\xEF\xBC\x8A";  // "＊"

bool IsContinuationByte(char c) {
  return (static_cast<unsigned char>(c) & 0xC0) == 0x80;
}

std::string Escape(absl::string_view s) {
  std::string out;
  out.reserve(s.size());
  for (const char c : s) {
    switch (c) {
      case '\\':
        out += "\\\\";
        break;
      case '\t':
        out += "\\t";
        break;
      case '\n':
        out += "\\n";
        break;
      case '\r':
        out += "\\r";
        break;
      default:
        out += c;
    }
  }
  return out;
}

std::string Unescape(absl::string_view s) {
  std::string out;
  out.reserve(s.size());
  for (size_t i = 0; i < s.size(); ++i) {
    if (s[i] != '\\' || i + 1 >= s.size()) {
      out += s[i];
      continue;
    }
    const char n = s[++i];
    switch (n) {
      case 't':
        out += '\t';
        break;
      case 'n':
        out += '\n';
        break;
      case 'r':
        out += '\r';
        break;
      default:
        out += n;  // "\\" and anything unknown
    }
  }
  return out;
}

std::vector<absl::string_view> SplitTabs(absl::string_view line) {
  std::vector<absl::string_view> fields;
  while (true) {
    const size_t tab = line.find('\t');
    fields.push_back(line.substr(0, tab));
    if (tab == absl::string_view::npos) break;
    line.remove_prefix(tab + 1);
  }
  return fields;
}

}  // namespace

// ---- TypingHistoryLog ----

void TypingHistoryLog::SetRetentionMinutes(uint32_t minutes) {
  retention_minutes_ =
      std::clamp(minutes, kMinRetentionMinutes, kMaxRetentionMinutes);
}

bool TypingHistoryLog::Add(bool deleted, absl::string_view text,
                           absl::string_view app, int64_t now_ms,
                           bool backward, bool no_topic) {
  if (text.empty()) return false;
  if (!entries_.empty()) {
    TypingHistoryEntry& last = entries_.back();
    if (last.deleted == deleted && last.app == app &&
        last.no_topic == no_topic &&
        now_ms >= last.last_ms && now_ms - last.last_ms <= kMergeGapMs &&
        last.text.size() + text.size() <= kMaxEntryBytes) {
      if (deleted && backward) {
        last.text.insert(0, text.data(), text.size());
      } else {
        last.text.append(text.data(), text.size());
      }
      last.last_ms = now_ms;
      return true;
    }
  }
  TypingHistoryEntry entry;
  entry.start_ms = now_ms;
  entry.last_ms = now_ms;
  entry.deleted = deleted;
  entry.app = std::string(app);
  entry.text = std::string(text);
  entry.no_topic = no_topic;
  entries_.push_back(std::move(entry));
  while (entries_.size() > kMaxEntries) entries_.pop_front();
  return true;
}

bool TypingHistoryLog::RemoveByStart(int64_t start_ms) {
  for (auto it = entries_.begin(); it != entries_.end(); ++it) {
    if (it->start_ms == start_ms) {
      entries_.erase(it);
      return true;
    }
  }
  return false;
}

bool TypingHistoryLog::RemoveExcluded(absl::string_view exclude_apps) {
  if (exclude_apps.empty()) return false;
  const size_t before = entries_.size();
  entries_.erase(std::remove_if(entries_.begin(), entries_.end(),
                                [exclude_apps](const TypingHistoryEntry& e) {
                                  return IsExcluded(e.app, exclude_apps);
                                }),
                 entries_.end());
  return entries_.size() != before;
}

namespace {

std::string LowerAsciiCopy(absl::string_view s) {
  std::string out(s);
  for (char& c : out) {
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  }
  return out;
}

// "C:\\Apps\\KeePass.EXE" -> "keepass.exe"
std::string NormalizeAppName(absl::string_view s) {
  const size_t slash = s.find_last_of("\\/");
  if (slash != absl::string_view::npos) s.remove_prefix(slash + 1);
  while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) {
    s.remove_prefix(1);
  }
  while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) {
    s.remove_suffix(1);
  }
  std::string name = LowerAsciiCopy(s);
  if (!name.empty() && name.find('.') == std::string::npos) name += ".exe";
  return name;
}

}  // namespace

// static
std::string TypingHistoryLog::CleanAppName(absl::string_view app) {
  if (app.size() > 260) return "";
  size_t i = 0;
  while (i < app.size()) {
    const unsigned char c = static_cast<unsigned char>(app[i]);
    size_t len = 0;
    char32_t cp = 0;
    if (c < 0x80) {
      if (c < 0x20 || c == 0x7F) return "";
      ++i;
      continue;
    } else if ((c & 0xE0) == 0xC0) {
      len = 2;
      cp = c & 0x1F;
    } else if ((c & 0xF0) == 0xE0) {
      len = 3;
      cp = c & 0x0F;
    } else if ((c & 0xF8) == 0xF0) {
      len = 4;
      cp = c & 0x07;
    } else {
      return "";
    }
    if (i + len > app.size()) return "";
    for (size_t k = 1; k < len; ++k) {
      const unsigned char t = static_cast<unsigned char>(app[i + k]);
      if ((t & 0xC0) != 0x80) return "";
      cp = (cp << 6) | (t & 0x3F);
    }
    // Overlong forms, surrogates, out of range, C1 controls, U+FFFD.
    if ((len == 2 && cp < 0x80) || (len == 3 && cp < 0x800) ||
        (len == 4 && cp < 0x10000) || cp > 0x10FFFF ||
        (cp >= 0xD800 && cp <= 0xDFFF) || (cp >= 0x80 && cp < 0xA0) ||
        cp == 0xFFFD) {
      return "";
    }
    i += len;
  }
  return std::string(app);
}

// static
bool TypingHistoryLog::IsExcluded(absl::string_view app,
                                  absl::string_view exclude_apps) {
  if (app.empty() || exclude_apps.empty()) return false;
  const std::string name = NormalizeAppName(app);
  size_t pos = 0;
  while (pos <= exclude_apps.size()) {
    size_t end = exclude_apps.find_first_of(",;\n\r \t", pos);
    if (end == absl::string_view::npos) end = exclude_apps.size();
    absl::string_view item = exclude_apps.substr(pos, end - pos);
    if (!item.empty() && NormalizeAppName(item) == name) {
      return true;
    }
    pos = end + 1;
  }
  return false;
}

bool TypingHistoryLog::Prune(int64_t now_ms) {
  const int64_t keep_ms = static_cast<int64_t>(retention_minutes_) * 60 * 1000;
  bool changed = false;
  while (!entries_.empty() && now_ms - entries_.front().last_ms > keep_ms) {
    entries_.pop_front();
    changed = true;
  }
  while (entries_.size() > kMaxEntries) {
    entries_.pop_front();
    changed = true;
  }
  return changed;
}

std::string TypingHistoryLog::Serialize() const {
  std::string out =
      "# sakiyomi: typing history (打った文字の履歴).\n"
      "# start_ms<TAB>last_ms<TAB>t (typed) or d (deleted)<TAB>app<TAB>text\n";
  for (const TypingHistoryEntry& e : entries_) {
    absl::StrAppend(&out, e.start_ms, "\t", e.last_ms, "\t",
                    e.deleted ? "d" : "t", "\t", Escape(e.app), "\t",
                    Escape(e.text), "\n");
  }
  return out;
}

// static
std::vector<TypingHistoryEntry> TypingHistoryLog::Parse(
    absl::string_view data) {
  std::vector<TypingHistoryEntry> result;
  while (!data.empty()) {
    const size_t eol = data.find('\n');
    absl::string_view line = data.substr(0, eol);
    data.remove_prefix(eol == absl::string_view::npos ? data.size() : eol + 1);
    if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
    if (line.empty() || line.front() == '#') continue;
    const std::vector<absl::string_view> f = SplitTabs(line);
    if (f.size() != 5 || (f[2] != "t" && f[2] != "d") || f[4].empty()) {
      continue;
    }
    TypingHistoryEntry e;
    e.start_ms = std::atoll(std::string(f[0]).c_str());
    e.last_ms = std::atoll(std::string(f[1]).c_str());
    if (e.start_ms <= 0 || e.last_ms < e.start_ms) continue;
    e.deleted = f[2] == "d";
    e.app = CleanAppName(Unescape(f[3]));
    e.text = Unescape(f[4]);
    result.push_back(std::move(e));
  }
  return result;
}

void TypingHistoryLog::Load(absl::string_view data, int64_t now_ms) {
  entries_.clear();
  for (TypingHistoryEntry& e : Parse(data)) entries_.push_back(std::move(e));
  std::stable_sort(entries_.begin(), entries_.end(),
                   [](const TypingHistoryEntry& a,
                      const TypingHistoryEntry& b) {
                     return a.start_ms < b.start_ms;
                   });
  Prune(now_ms);
}

// static
std::string TypingHistoryLog::Mask(absl::string_view text) {
  if (text.empty()) return "";
  const size_t n = std::max<size_t>(1, Util::CharsLen(text));
  std::string out;
  out.reserve(n * kMaskChar.size());
  for (size_t i = 0; i < n; ++i) out.append(kMaskChar);
  return out;
}

// static
std::string TypingHistoryLog::RemovedText(absl::string_view before,
                                          absl::string_view after) {
  if (after.size() >= before.size()) return "";
  // Common prefix, backed off to a character boundary.
  size_t prefix = 0;
  while (prefix < after.size() && before[prefix] == after[prefix]) ++prefix;
  while (prefix > 0 && prefix < before.size() &&
         IsContinuationByte(before[prefix])) {
    --prefix;
  }
  // Common suffix within what is left, also on a character boundary.
  const size_t max_suffix = after.size() - prefix;
  size_t suffix = 0;
  while (suffix < max_suffix &&
         before[before.size() - 1 - suffix] == after[after.size() - 1 - suffix]) {
    ++suffix;
  }
  while (suffix > 0 && IsContinuationByte(before[before.size() - suffix])) {
    --suffix;
  }
  if (prefix + suffix != after.size()) return "";  // not a plain removal
  const absl::string_view removed =
      before.substr(prefix, before.size() - prefix - suffix);
  if (removed.empty()) return "";
  return std::string(removed);
}

// ---- TypingHistory (process-wide) ----

namespace {

int64_t NowMs() { return absl::ToUnixMillis(Clock::GetAbslTime()); }

struct State {
  std::mutex mu;
  // Held while one writer takes the work and writes it, so two writers
  // (the thread and FlushForTest) never write out of order.
  std::mutex write_mu;
  std::condition_variable cv;
  TypingHistoryLog log;
  bool enabled = false;
  bool applied_once = false;
  bool dirty = false;
  bool delete_file = false;
  bool thread_started = false;
  std::string exclude_apps;
};

State& S() {
  static State* state = new State();
  return *state;
}

void WriteNow(const std::string& data, bool remove) {
  const std::string path = TypingHistory::FilePath();
  if (remove) {
    TypingHistory::DeleteFiles();
    return;
  }
  // Never write the history in the clear: if it cannot be sealed, skip.
  std::string sealed;
  if (!SealTypingHistory(data, &sealed)) return;
  const std::string tmp = path + ".tmp";
  if (!FileUtil::SetContents(tmp, sealed).ok()) return;
  if (!FileUtil::AtomicRename(tmp, path).ok()) {
    FileUtil::UnlinkIfExists(tmp).IgnoreError();
    return;
  }
  // The plain file of older versions must not stay next to the new one.
  SecureDeleteFile(TypingHistory::LegacyFilePath());
}

// Reads the stored history: the sealed file first, else the old plain file.
// |from_legacy| tells which one was read.
bool ReadStoredFile(std::string* text, bool* from_legacy) {
  if (from_legacy != nullptr) *from_legacy = false;
  const auto sealed = FileUtil::GetContents(TypingHistory::FilePath());
  if (sealed.ok()) {
    return OpenTypingHistory(*sealed, text);
  }
  const auto legacy = FileUtil::GetContents(TypingHistory::LegacyFilePath());
  if (legacy.ok()) {
    *text = *legacy;
    if (from_legacy != nullptr) *from_legacy = true;
    return true;
  }
  return false;
}

// Takes what has to be written. Called with the lock held.
bool TakeWorkLocked(State& s, std::string* data, bool* remove) {
  if (s.delete_file) {
    s.delete_file = false;
    s.dirty = false;
    *remove = true;
    data->clear();
    return true;
  }
  if (s.dirty) {
    s.dirty = false;
    s.log.Prune(NowMs());
    *remove = s.log.empty();
    *data = *remove ? std::string() : s.log.Serialize();
    return true;
  }
  return false;
}

void WriterLoop() {
  State& s = S();
  while (true) {
    {
      std::unique_lock<std::mutex> lock(s.mu);
      s.cv.wait(lock, [&s] { return s.dirty || s.delete_file; });
      // Gather a burst of typing into one write (notifications in between do
      // not cut the wait short). The whole file is rewritten each time, so
      // a long history (days of typing) is written less often.
      const size_t entries = s.log.entries().size();
      const int wait_ms = entries < 5000 ? 800 : entries < 30000 ? 3000 : 8000;
      const auto deadline = std::chrono::steady_clock::now() +
                            std::chrono::milliseconds(wait_ms);
      s.cv.wait_until(lock, deadline, [] { return false; });
    }
    std::lock_guard<std::mutex> write_lock(s.write_mu);
    std::string data;
    bool remove = false;
    {
      std::lock_guard<std::mutex> lock(s.mu);
      if (!TakeWorkLocked(s, &data, &remove)) continue;
    }
    WriteNow(data, remove);
  }
}

void WakeWriterLocked(State& s) {
  if (!s.thread_started) {
    s.thread_started = true;
    std::thread(WriterLoop).detach();
  }
  s.cv.notify_one();
}

// Gives the converter a copy of the newest typed text (RAM only; see
// prediction/recent_typed_text.h). Deleted text, text marked no_topic and
// (by RecentTypedText) masked text are left out. Called with the lock held
// after every change; cheap: at most the newest few thousand characters.
void PublishLocked(const State& s) {
  prediction::RecentTypedText& recent = prediction::RecentTypedText::Global();
  if (!s.enabled) {
    recent.Disable();
    return;
  }
  std::vector<prediction::RecentTypedText::Piece> pieces;
  size_t chars = 0;
  const auto& entries = s.log.entries();
  for (auto it = entries.rbegin(); it != entries.rend(); ++it) {
    if (pieces.size() >= prediction::RecentTypedText::kMaxPieces ||
        chars >= prediction::RecentTypedText::kMaxChars) {
      break;
    }
    if (it->deleted || it->no_topic) continue;
    prediction::RecentTypedText::Piece piece;
    piece.time_ms = it->last_ms;
    piece.app = it->app;
    piece.text = it->text;
    chars += Util::CharsLen(piece.text);
    pieces.push_back(std::move(piece));
  }
  std::reverse(pieces.begin(), pieces.end());
  recent.Replace(std::move(pieces),
                 static_cast<int64_t>(s.log.retention_minutes()) * 60 * 1000);
}

}  // namespace

// static
std::string TypingHistory::FilePath() {
  return FileUtil::JoinPath(SystemUtil::GetUserProfileDirectory(), kFileName);
}

// static
std::string TypingHistory::LegacyFilePath() {
  return FileUtil::JoinPath(SystemUtil::GetUserProfileDirectory(),
                            kLegacyFileName);
}

// static
bool TypingHistory::ReadStored(std::string* text) {
  return ReadStoredFile(text, nullptr);
}

// static
void TypingHistory::DeleteFiles() {
  FileUtil::UnlinkIfExists(FilePath()).IgnoreError();
  SecureDeleteFile(LegacyFilePath());
}

// static
void TypingHistory::DeleteEntryInFile(int64_t start_ms) {
  std::string text;
  if (!ReadStoredFile(&text, nullptr)) return;
  TypingHistoryLog log;
  log.SetRetentionMinutes(TypingHistoryLog::kMaxRetentionMinutes);
  log.Load(text, NowMs());
  if (!log.RemoveByStart(start_ms)) return;
  std::lock_guard<std::mutex> write_lock(S().write_mu);
  WriteNow(log.Serialize(), log.empty());
}

namespace {

void ApplyLocked(State& s, bool enabled, uint32_t retention_minutes,
                 absl::string_view exclude_apps) {
  s.log.SetRetentionMinutes(retention_minutes);
  if (s.exclude_apps != exclude_apps) {
    s.exclude_apps = std::string(exclude_apps);
    // Apps that were put on the list are forgotten at once.
    if (s.enabled && s.log.RemoveExcluded(s.exclude_apps)) {
      s.dirty = true;
      WakeWriterLocked(s);
    }
  }
  prediction::RecentTypedText::Global().SetExcludedApps(
      s.exclude_apps, &TypingHistoryLog::IsExcluded);
  if (s.applied_once && enabled == s.enabled) return;
  const bool first = !s.applied_once;
  s.applied_once = true;
  s.enabled = enabled;
  if (enabled) {
    // Read what an earlier server process left (cheap: at most one hour or
    // one day of typing).
    std::string contents;
    bool from_legacy = false;
    if (ReadStoredFile(&contents, &from_legacy)) {
      s.log.Load(contents, NowMs());
      if (s.log.RemoveExcluded(s.exclude_apps) || from_legacy) {
        // An app was put on the list while the server was not running, or
        // convert the old plain file: the writer thread writes the sealed
        // file, which also wipes and deletes the plain one.
        s.dirty = true;
        WakeWriterLocked(s);
      }
    }
    return;
  }
  s.log.Clear();
  // Off: delete the file (also at the first call, in case it was switched
  // off while the server was not running).
  if (first) {
    if (FileUtil::FileExists(TypingHistory::FilePath()).ok() ||
        FileUtil::FileExists(TypingHistory::LegacyFilePath()).ok()) {
      s.delete_file = true;
      WakeWriterLocked(s);
    }
    return;
  }
  s.delete_file = true;
  WakeWriterLocked(s);
}

}  // namespace

// static
void TypingHistory::Apply(bool enabled, uint32_t retention_minutes,
                          absl::string_view exclude_apps) {
  State& s = S();
  std::lock_guard<std::mutex> lock(s.mu);
  ApplyLocked(s, enabled, retention_minutes, exclude_apps);
  PublishLocked(s);
}

// static
bool TypingHistory::IsEnabled() {
  State& s = S();
  std::lock_guard<std::mutex> lock(s.mu);
  return s.enabled;
}

namespace {

void Record(bool deleted, absl::string_view text, absl::string_view app,
            bool backward, bool mask, bool no_topic) {
  if (text.empty()) return;
  State& s = S();
  std::lock_guard<std::mutex> lock(s.mu);
  if (!s.enabled) return;
  if (TypingHistoryLog::IsExcluded(app, s.exclude_apps)) return;
  const std::string stored =
      mask ? TypingHistoryLog::Mask(text) : std::string(text);
  const int64_t now = NowMs();
  const bool pruned = s.log.Prune(now);
  const bool added = s.log.Add(deleted, stored, app, now, backward, no_topic);
  if (added) {
    s.dirty = true;
    WakeWriterLocked(s);
  }
  // Only typed text is topic evidence: a deletion changes nothing there.
  if (pruned || (added && !deleted)) PublishLocked(s);
}

}  // namespace

// static
void TypingHistory::RecordTyped(absl::string_view text, absl::string_view app,
                                bool mask, bool topic_ok) {
  Record(/*deleted=*/false, text, app, /*backward=*/false, mask,
         /*no_topic=*/!topic_ok);
}

// static
void TypingHistory::RecordDeleted(absl::string_view text,
                                  absl::string_view app, bool backward,
                                  bool mask) {
  Record(/*deleted=*/true, text, app, backward, mask, /*no_topic=*/true);
}

// static
void TypingHistory::Clear() {
  State& s = S();
  std::lock_guard<std::mutex> lock(s.mu);
  s.log.Clear();
  s.delete_file = true;
  WakeWriterLocked(s);
  PublishLocked(s);
}

// static
void TypingHistory::DeleteEntry(int64_t start_ms) {
  State& s = S();
  std::lock_guard<std::mutex> lock(s.mu);
  if (s.log.RemoveByStart(start_ms)) {
    s.dirty = true;
    WakeWriterLocked(s);
    PublishLocked(s);
  }
}

// static
void TypingHistory::ResetForTest() {
  State& s = S();
  std::lock_guard<std::mutex> lock(s.mu);
  s.log.Clear();
  s.enabled = false;
  s.applied_once = false;
  s.dirty = false;
  s.delete_file = false;
  s.exclude_apps.clear();
}

// static
void TypingHistory::FlushForTest() {
  State& s = S();
  std::lock_guard<std::mutex> write_lock(s.write_mu);
  std::string data;
  bool remove = false;
  {
    std::lock_guard<std::mutex> lock(s.mu);
    if (!TakeWorkLocked(s, &data, &remove)) return;
  }
  WriteNow(data, remove);
}

}  // namespace session
}  // namespace mozc
