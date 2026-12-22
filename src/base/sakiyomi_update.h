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

// sakiyomi stage 6: update check. Pure logic (no network, no Windows API):
// the build id, comparing it with a release tag, reading the GitHub
// "releases/latest" answer, deciding whether a download URL is one we are
// willing to run, and (round 9) the plain Japanese texts of the update
// window: the version line, the download progress line, and what each
// result of the install means. The Windows part is
// gui/tool/sakiyomi_update_win.cc.
//
// A build id looks like "20261204-1530-abc1234" (UTC date, UTC time, short
// commit). The release tag is "build-" + the build id. A developer build has
// the id "dev" and is older than every release.

#ifndef MOZC_BASE_SAKIYOMI_UPDATE_H_
#define MOZC_BASE_SAKIYOMI_UPDATE_H_

#include <cstdint>
#include <string>

#include "base/sakiyomi_urls.h"

namespace mozc::sakiyomi_update {

// Where the latest release is looked up (by the repository number, which a
// rename does not change), and where its files are under the name that this
// build knows. See base/sakiyomi_urls.h.
inline constexpr const char* kLatestReleaseApiUrl =
    sakiyomi_urls::kLatestReleaseApiUrl;
inline constexpr const char* kDownloadUrlPrefix =
    sakiyomi_urls::kReleaseDownloadPrefix;
// Where the user can download by hand without logging in.
inline constexpr const char* kLatestReleasePageUrl =
    sakiyomi_urls::kLatestReleasePageUrl;

// The id embedded at build time (base/sakiyomi_build_id.inc), "dev" if none.
const char* CurrentBuildId();

// "20261204-1530-abc1234" or "build-20261204-1530-abc1234" -> the sortable
// stamp 202612041530. Returns false for anything else (including "dev").
bool ParseBuildId(const std::string& id_or_tag, int64_t* stamp);

// True when `latest_tag` is strictly newer than `current_id`. A current id
// that does not parse ("dev") is older than any valid tag; an invalid tag is
// never newer. Equal stamps are compared by the commit part: different
// commits with the same minute are treated as not newer (the same build).
bool IsNewer(const std::string& current_id, const std::string& latest_tag);

struct ReleaseInfo {
  std::string tag;           // tag_name
  std::string page_url;      // html_url
  std::string msi_url;       // browser_download_url of the first .msi asset
  std::string msi_sha256;    // lower-case hex from the asset "digest", or ""
  uint64_t msi_size = 0;     // "size" of that asset in bytes, 0 if not given
};

// Reads the JSON of GET /releases/latest. Tolerant, no JSON library: finds
// "tag_name", "html_url" and the first asset whose name ends in ".msi".
// Returns false when there is no tag or no msi asset.
bool ParseLatestRelease(const std::string& json, ReleaseInfo* info);

// Whether the msi that `info` names may be downloaded. `info` must come from
// the answer to kLatestReleaseApiUrl, which GitHub gives for the repository
// number; that is what makes the names in it ours. Checked here:
// - msi_url is "https://github.com/<owner>/<repository>/releases/download/
//   <tag>/<file>.msi" with the tag of this release, and nothing else in it
//   (no spaces, quotes, "%", "?", ".." or further folders);
// - page_url is the page of the same release in the same repository;
// - when <owner>/<repository> is not the name that this build knows (the user
//   or the repository was renamed), GitHub also gave the size and the
//   SHA-256, so that the downloaded file is checked against them.
// The HTTP layers follow GitHub's redirect to its download host by
// themselves, https only.
bool IsTrustedRelease(const ReleaseInfo& info);

// ---- texts of the update window (round 9), UTF-8 ----

// A build id or tag for people, in local time: "2026年12月4日 15:30".
// `utc_offset_minutes` is local time minus UTC (Japan: +540). A developer
// build or anything that is not a build id gives "開発版".
std::string BuildIdForPeople(const std::string& id_or_tag,
                             int utc_offset_minutes);

// "今の版：2026年12月4日 15:30 → 新しい版：2026年12月15日 9:00"
std::string VersionChangeText(const std::string& current_id,
                              const std::string& latest_tag,
                              int utc_offset_minutes);

// 0..100 when `total` is known (> 0), else -1. Never more than 100.
int DownloadPercent(uint64_t done, uint64_t total);
// "ダウンロードしています… 42%" when the size is known, else
// "ダウンロードしています… 12.3 MB".
std::string DownloadProgressText(uint64_t done, uint64_t total);

// What a result means for the person, and which buttons make sense.
struct Message {
  std::string title;        // first line, short
  std::string body;         // what it means and what to do
  bool retry = false;       // offer "もう一度試す"
  bool browser = false;     // offer "ブラウザで開く" (the download page)
};

// The update check could not get an answer. `offline`: Windows says there is
// no internet connection at all (then the browser is no help either, so it
// is not offered).
Message CheckFailedMessage(bool offline);
// The answer named a download place that is not this repository's releases.
Message UntrustedDownloadMessage();
// The download stopped (network) or was stopped by the person.
Message DownloadFailedMessage(bool offline);
Message DownloadCancelledMessage();
// The file did not match the checksum GitHub gave.
Message ChecksumFailedMessage();

// How an install attempt ended. `code` is the exit code of msiexec, or the
// Windows error of starting it elevated (ERROR_CANCELLED 1223 when "いいえ"
// was chosen in the Windows confirmation).
enum class InstallOutcome {
  kDone,                  // 0
  kDoneCleanupAtRestart,  // 3010 / 1641: works now, old files go at a restart
  kDeclined,              // 1223 (UAC "いいえ") / 1602 (cancelled)
  kBusy,                  // 1618: another installation is running
  kFailed,                // anything else
};
InstallOutcome ClassifyInstallExitCode(uint32_t code);
Message InstallMessage(InstallOutcome outcome);

}  // namespace mozc::sakiyomi_update

#endif  // MOZC_BASE_SAKIYOMI_UPDATE_H_
