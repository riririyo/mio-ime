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

#include "base/sakiyomi_update.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>

namespace mozc::sakiyomi_update {
namespace {

// The build id is written by the release workflow before the build; the
// committed file says "dev".
constexpr char kBuildId[] =
#include "base/sakiyomi_build_id.inc"
    ;

bool IsDigits(const std::string& s, size_t from, size_t len) {
  if (from + len > s.size()) return false;
  for (size_t i = from; i < from + len; ++i) {
    if (s[i] < '0' || s[i] > '9') return false;
  }
  return true;
}

struct Parsed {
  int64_t stamp = 0;
  std::string commit;
};

bool Parse(const std::string& id_or_tag, Parsed* out) {
  std::string s = id_or_tag;
  const std::string prefix = "build-";
  if (s.compare(0, prefix.size(), prefix) == 0) s = s.substr(prefix.size());
  // YYYYMMDD-HHMM-<hex>
  if (s.size() < 15 || !IsDigits(s, 0, 8) || s[8] != '-' ||
      !IsDigits(s, 9, 4) || s[13] != '-') {
    return false;
  }
  const std::string commit = s.substr(14);
  if (commit.empty() || commit.size() > 40) return false;
  for (char c : commit) {
    const bool hex = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
    if (!hex) return false;
  }
  out->stamp = std::stoll(s.substr(0, 8)) * 10000 + std::stoll(s.substr(9, 4));
  out->commit = commit;
  return true;
}

// Reads a JSON string value that starts at `pos` (just after the opening
// quote). Handles \" \\ \/ \n \t and \uXXXX (kept as '?'; urls do not use it).
std::string ReadString(const std::string& json, size_t pos, size_t* end) {
  std::string out;
  size_t i = pos;
  while (i < json.size() && json[i] != '"') {
    if (json[i] == '\\' && i + 1 < json.size()) {
      const char c = json[i + 1];
      switch (c) {
        case 'n': out.push_back('\n'); break;
        case 't': out.push_back('\t'); break;
        case 'u': out.push_back('?'); i += 4; break;
        default: out.push_back(c); break;
      }
      i += 2;
    } else {
      out.push_back(json[i++]);
    }
  }
  if (end != nullptr) *end = i;
  return out;
}

// Value of the first "key": "value" at or after `from`.
bool FindString(const std::string& json, const std::string& key, size_t from,
                std::string* value, size_t* after) {
  const std::string needle = "\"" + key + "\"";
  size_t p = json.find(needle, from);
  while (p != std::string::npos) {
    size_t q = p + needle.size();
    while (q < json.size() && (json[q] == ' ' || json[q] == '\n' ||
                               json[q] == '\r' || json[q] == '\t')) {
      ++q;
    }
    if (q < json.size() && json[q] == ':') {
      ++q;
      while (q < json.size() && (json[q] == ' ' || json[q] == '\n' ||
                                 json[q] == '\r' || json[q] == '\t')) {
        ++q;
      }
      if (q < json.size() && json[q] == '"') {
        size_t end = 0;
        *value = ReadString(json, q + 1, &end);
        if (after != nullptr) *after = end;
        return true;
      }
    }
    p = json.find(needle, p + 1);
  }
  return false;
}

// Value of the first "key": <digits> in `json`. Returns false when there is
// none or it is not a plain non-negative integer.
bool FindNumber(const std::string& json, const std::string& key,
                uint64_t* value) {
  const std::string needle = "\"" + key + "\"";
  size_t p = json.find(needle);
  while (p != std::string::npos) {
    size_t q = p + needle.size();
    while (q < json.size() && (json[q] == ' ' || json[q] == '\n' ||
                               json[q] == '\r' || json[q] == '\t')) {
      ++q;
    }
    if (q < json.size() && json[q] == ':') {
      ++q;
      while (q < json.size() && (json[q] == ' ' || json[q] == '\n' ||
                                 json[q] == '\r' || json[q] == '\t')) {
        ++q;
      }
      uint64_t v = 0;
      size_t digits = 0;
      while (q < json.size() && json[q] >= '0' && json[q] <= '9' &&
             digits < 19) {
        v = v * 10 + static_cast<uint64_t>(json[q] - '0');
        ++q;
        ++digits;
      }
      if (digits > 0) {
        *value = v;
        return true;
      }
    }
    p = json.find(needle, p + 1);
  }
  return false;
}

// The next object of the array that `*pos` stands in (at its "[" or after one
// of its objects). `*own` gets the object's text without the objects inside it
// (an asset holds its uploader, in any place), so that a key found in it is
// the object's own. Returns false at the end of the array.
bool NextObject(const std::string& json, size_t* pos, std::string* own) {
  own->clear();
  int depth = 0;
  bool in_string = false;
  for (size_t i = *pos + 1; i < json.size(); ++i) {
    const char c = json[i];
    const bool skipped = depth != 1;
    if (in_string) {
      if (c == '\\' && i + 1 < json.size()) {
        if (!skipped) own->append(json, i, 2);
        ++i;
        continue;
      }
      if (c == '"') in_string = false;
    } else if (c == '"') {
      in_string = true;
    } else if (c == '{') {
      ++depth;
      continue;
    } else if (c == '}') {
      if (--depth == 0) {
        *pos = i;
        return true;
      }
      if (depth < 0) return false;
      continue;
    } else if (c == ']' && depth == 0) {
      return false;
    }
    if (!skipped) own->push_back(c);
  }
  return false;
}

bool EndsWith(const std::string& s, const std::string& suffix) {
  return s.size() >= suffix.size() &&
         s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
}

// One part of a GitHub path: letters, digits, "-", "_", "." and not only dots.
bool IsPlainName(const std::string& s) {
  bool other_than_dots = false;
  for (char c : s) {
    const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                    (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.';
    if (!ok) return false;
    if (c != '.') other_than_dots = true;
  }
  return other_than_dots;
}

// "https://github.com/<owner>/<repository>" + `middle` + rest
// -> "<owner>/<repository>" and rest.
bool SplitReleaseUrl(const std::string& url, const std::string& middle,
                     std::string* repository, std::string* rest) {
  const std::string host = "https://github.com/";
  if (url.compare(0, host.size(), host) != 0) return false;
  const size_t slash = url.find('/', host.size());
  if (slash == std::string::npos) return false;
  const size_t end = url.find('/', slash + 1);
  if (end == std::string::npos) return false;
  if (!IsPlainName(url.substr(host.size(), slash - host.size())) ||
      !IsPlainName(url.substr(slash + 1, end - slash - 1)) ||
      url.compare(end, middle.size(), middle) != 0) {
    return false;
  }
  *repository = url.substr(host.size(), end - host.size());
  *rest = url.substr(end + middle.size());
  return true;
}

bool IsSha256(const std::string& s) {
  if (s.size() != 64) return false;
  for (char c : s) {
    if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
  }
  return true;
}

}  // namespace

const char* CurrentBuildId() { return kBuildId; }

bool ParseBuildId(const std::string& id_or_tag, int64_t* stamp) {
  Parsed p;
  if (!Parse(id_or_tag, &p)) return false;
  if (stamp != nullptr) *stamp = p.stamp;
  return true;
}

bool IsNewer(const std::string& current_id, const std::string& latest_tag) {
  Parsed latest;
  if (!Parse(latest_tag, &latest)) return false;
  Parsed current;
  if (!Parse(current_id, &current)) return true;
  return latest.stamp > current.stamp;
}

bool ParseLatestRelease(const std::string& json, ReleaseInfo* info) {
  ReleaseInfo r;
  if (!FindString(json, "tag_name", 0, &r.tag, nullptr) || r.tag.empty()) {
    return false;
  }
  const size_t assets = json.find("\"assets\"");
  // The release's own page. The people named in the answer (author, uploader)
  // have an "html_url" too, before or after it.
  std::string page;
  size_t page_end = 0;
  while (FindString(json, "html_url", page_end, &page, &page_end)) {
    if (page.find("/releases/tag/") != std::string::npos) {
      r.page_url = page;
      break;
    }
  }
  if (assets == std::string::npos) return false;
  // The first asset that is an msi.
  size_t pos = json.find('[', assets);
  std::string asset;
  while (pos != std::string::npos && NextObject(json, &pos, &asset)) {
    std::string url;
    if (!FindString(asset, "browser_download_url", 0, &url, nullptr) ||
        !EndsWith(url, ".msi")) {
      continue;
    }
    r.msi_url = url;
    uint64_t size = 0;
    if (FindNumber(asset, "size", &size)) r.msi_size = size;
    std::string digest;
    if (FindString(asset, "digest", 0, &digest, nullptr)) {
      const std::string pre = "sha256:";
      if (digest.compare(0, pre.size(), pre) == 0) {
        r.msi_sha256 = digest.substr(pre.size());
        for (char& c : r.msi_sha256) {
          if (c >= 'A' && c <= 'F') c = static_cast<char>(c - 'A' + 'a');
        }
      }
    }
    break;
  }
  if (r.msi_url.empty()) return false;
  *info = r;
  return true;
}

bool IsTrustedRelease(const ReleaseInfo& info) {
  if (!ParseBuildId(info.tag, nullptr)) return false;
  std::string file_repository;
  std::string file;
  if (!SplitReleaseUrl(info.msi_url, "/releases/download/" + info.tag + "/",
                       &file_repository, &file) ||
      file.size() <= 4 || !EndsWith(file, ".msi") || !IsPlainName(file)) {
    return false;
  }
  std::string page_repository;
  std::string rest;
  if (!SplitReleaseUrl(info.page_url, "/releases/tag/" + info.tag,
                       &page_repository, &rest) ||
      !rest.empty() || page_repository != file_repository) {
    return false;
  }
  if (file_repository == SAKIYOMI_GITHUB_REPOSITORY) return true;
  // Renamed: the file must be the one that GitHub described.
  return info.msi_size > 0 && IsSha256(info.msi_sha256);
}

// ---- texts of the update window ----

namespace {

// Howard Hinnant's civil-date algorithms (proleptic Gregorian calendar).
int64_t DaysFromCivil(int64_t y, int64_t m, int64_t d) {
  y -= m <= 2 ? 1 : 0;
  const int64_t era = (y >= 0 ? y : y - 399) / 400;
  const int64_t yoe = y - era * 400;
  const int64_t doy = (153 * (m > 2 ? m - 3 : m + 9) + 2) / 5 + d - 1;
  const int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + doe - 719468;
}

void CivilFromDays(int64_t z, int64_t* y, int64_t* m, int64_t* d) {
  z += 719468;
  const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
  const int64_t doe = z - era * 146097;
  const int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  const int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const int64_t mp = (5 * doy + 2) / 153;
  *d = doy - (153 * mp + 2) / 5 + 1;
  *m = mp < 10 ? mp + 3 : mp - 9;
  *y = yoe + era * 400 + (*m <= 2 ? 1 : 0);
}

int64_t DaysInMonth(int64_t y, int64_t m) {
  static const int kDays[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  if (m == 2) {
    const bool leap = (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
    return leap ? 29 : 28;
  }
  return kDays[m - 1];
}

}  // namespace

std::string BuildIdForPeople(const std::string& id_or_tag,
                             int utc_offset_minutes) {
  const std::string kDev = "開発版";
  int64_t stamp = 0;
  if (!ParseBuildId(id_or_tag, &stamp)) return kDev;
  const int64_t minute = stamp % 100;
  const int64_t hour = stamp / 100 % 100;
  const int64_t day = stamp / 10000 % 100;
  const int64_t month = stamp / 1000000 % 100;
  const int64_t year = stamp / 100000000;
  if (month < 1 || month > 12 || day < 1 || day > DaysInMonth(year, month) ||
      hour > 23 || minute > 59) {
    return kDev;
  }
  // Minutes since 1970-01-01 00:00 UTC, moved to local time.
  int64_t t = (DaysFromCivil(year, month, day) * 24 + hour) * 60 + minute +
              utc_offset_minutes;
  int64_t days = t / 1440;
  int64_t rest = t % 1440;
  if (rest < 0) {
    rest += 1440;
    --days;
  }
  int64_t y = 0, m = 0, d = 0;
  CivilFromDays(days, &y, &m, &d);
  char buf[64];
  std::snprintf(buf, sizeof(buf), "%lld年%lld月%lld日 %lld:%02lld",
                static_cast<long long>(y), static_cast<long long>(m),
                static_cast<long long>(d), static_cast<long long>(rest / 60),
                static_cast<long long>(rest % 60));
  return buf;
}

std::string VersionChangeText(const std::string& current_id,
                              const std::string& latest_tag,
                              int utc_offset_minutes) {
  return "今の版：" + BuildIdForPeople(current_id, utc_offset_minutes) +
         " → 新しい版：" + BuildIdForPeople(latest_tag, utc_offset_minutes);
}

int DownloadPercent(uint64_t done, uint64_t total) {
  if (total == 0) return -1;
  if (done >= total) return 100;
  return static_cast<int>(done * 100 / total);
}

std::string DownloadProgressText(uint64_t done, uint64_t total) {
  const std::string head = "ダウンロードしています… ";
  const int percent = DownloadPercent(done, total);
  if (percent >= 0) return head + std::to_string(percent) + "%";
  char buf[32];
  std::snprintf(buf, sizeof(buf), "%.1f MB",
                static_cast<double>(done) / (1024.0 * 1024.0));
  return head + buf;
}

Message CheckFailedMessage(bool offline) {
  Message m;
  if (offline) {
    m.title = "インターネットにつながっていないようです。";
    m.body = "つながってから「もう一度試す」を押してください。";
    m.retry = true;
    return m;
  }
  m.title = "更新を確認できませんでした。";
  m.body =
      "少し時間をおいて「もう一度試す」を押してください。"
      "ブラウザでダウンロードページを開いて、手で入れることもできます。";
  m.retry = true;
  m.browser = true;
  return m;
}

Message UntrustedDownloadMessage() {
  Message m;
  m.title = "更新を確認できませんでした。";
  m.body =
      "新しい版のダウンロード先が、いつもの場所ではありませんでした。"
      "安全のため、ダウンロードしません。";
  m.browser = true;
  return m;
}

Message DownloadFailedMessage(bool offline) {
  Message m;
  m.retry = true;
  if (offline) {
    m.title = "ダウンロードの途中で、インターネットが切れたようです。";
    m.body = "つながってから「もう一度試す」を押してください。"
             "今までの版はそのまま使えます。";
    return m;
  }
  m.title = "ダウンロードできませんでした。";
  m.body =
      "今までの版はそのまま使えます。「もう一度試す」を押すか、"
      "ブラウザでダウンロードページを開いて手で入れてください。";
  m.browser = true;
  return m;
}

Message DownloadCancelledMessage() {
  Message m;
  m.title = "ダウンロードをやめました。";
  m.body = "何も入れていません。今までの版をそのまま使えます。";
  m.retry = true;
  return m;
}

Message ChecksumFailedMessage() {
  Message m;
  m.title = "ダウンロードしたファイルが壊れていました。";
  m.body = "入れずに消しました。「もう一度試す」でダウンロードし直します。";
  m.retry = true;
  return m;
}

InstallOutcome ClassifyInstallExitCode(uint32_t code) {
  switch (code) {
    case 0:
      return InstallOutcome::kDone;
    case 3010:  // ERROR_SUCCESS_REBOOT_REQUIRED
    case 1641:  // ERROR_SUCCESS_REBOOT_INITIATED
      return InstallOutcome::kDoneCleanupAtRestart;
    case 1223:  // ERROR_CANCELLED: "いいえ" in the Windows confirmation
    case 1602:  // ERROR_INSTALL_USEREXIT
      return InstallOutcome::kDeclined;
    case 1618:  // ERROR_INSTALL_ALREADY_RUNNING
      return InstallOutcome::kBusy;
    default:
      return InstallOutcome::kFailed;
  }
}

Message InstallMessage(InstallOutcome outcome) {
  Message m;
  switch (outcome) {
    case InstallOutcome::kDone:
      m.title = "更新が終わりました（再起動は不要です）。";
      m.body = "これから開くアプリから、新しい版で動きます。";
      break;
    case InstallOutcome::kDoneCleanupAtRestart:
      m.title = "更新が終わりました（今すぐの再起動は不要です）。";
      m.body =
          "これから開くアプリから、新しい版で動きます。古いファイルの一部は、"
          "次に Windows を再起動したときに片づけられます。";
      break;
    case InstallOutcome::kDeclined:
      m.title = "インストールしませんでした。";
      m.body =
          "Windows の確認画面で『はい』が押されなかったためです。"
          "今までの版をそのまま使えます。入れるときは「もう一度試す」を"
          "押してください。";
      m.retry = true;
      break;
    case InstallOutcome::kBusy:
      m.title = "ほかのインストールが動いているため、始められませんでした。";
      m.body =
          "今までの版をそのまま使えます。少し待ってから「もう一度試す」を"
          "押してください。";
      m.retry = true;
      break;
    case InstallOutcome::kFailed:
      m.title = "インストールできませんでした。";
      m.body =
          "今までの版をそのまま使えます。「もう一度試す」を押すか、"
          "ブラウザでダウンロードページを開いて手で入れてください。";
      m.retry = true;
      m.browser = true;
      break;
  }
  return m;
}

}  // namespace mozc::sakiyomi_update
