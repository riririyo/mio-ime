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
#include "base/sakiyomi_urls.h"

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <string>

#include "testing/gunit.h"

namespace mozc::sakiyomi_update {
namespace {

TEST(SakiyomiUpdateTest, ParseBuildId) {
  int64_t stamp = 0;
  EXPECT_TRUE(ParseBuildId("20261204-1530-abc1234", &stamp));
  EXPECT_EQ(stamp, 202612041530);
  EXPECT_TRUE(ParseBuildId("build-20261204-1530-abc1234", &stamp));
  EXPECT_EQ(stamp, 202612041530);
  EXPECT_FALSE(ParseBuildId("dev", &stamp));
  EXPECT_FALSE(ParseBuildId("", &stamp));
  EXPECT_FALSE(ParseBuildId("build-2026120-1530-abc", &stamp));
  EXPECT_FALSE(ParseBuildId("20261204-1530-XYZ", &stamp));
  EXPECT_FALSE(ParseBuildId("v1.2.3", &stamp));
}

TEST(SakiyomiUpdateTest, IsNewer) {
  const std::string current = "20261204-1530-abc1234";
  EXPECT_TRUE(IsNewer(current, "build-20261204-1531-def5678"));
  EXPECT_TRUE(IsNewer(current, "build-20261205-0000-def5678"));
  EXPECT_TRUE(IsNewer(current, "build-20270101-0000-def5678"));
  // Same minute / older / same: not newer.
  EXPECT_FALSE(IsNewer(current, "build-20261204-1530-def5678"));
  EXPECT_FALSE(IsNewer(current, "build-20261204-1529-def5678"));
  EXPECT_FALSE(IsNewer(current, "build-20261203-2359-def5678"));
  EXPECT_FALSE(IsNewer(current, "build-20261204-1530-abc1234"));
  // A developer build is older than every release; junk tags are never newer.
  EXPECT_TRUE(IsNewer("dev", "build-20261204-1530-abc1234"));
  EXPECT_FALSE(IsNewer("dev", "latest"));
  EXPECT_FALSE(IsNewer(current, ""));
}

TEST(SakiyomiUpdateTest, EmbeddedBuildIdIsAString) {
  ASSERT_NE(CurrentBuildId(), nullptr);
  EXPECT_FALSE(std::string(CurrentBuildId()).empty());
}

constexpr char kJson[] = R"({
  "url": "https://api.github.com/repos/riririyo/mio-ime/releases/1",
  "html_url": "https://github.com/riririyo/mio-ime/releases/tag/build-20261204-1530-abc1234",
  "tag_name": "build-20261204-1530-abc1234",
  "name": "sakiyomi 2026-12-04 15:30",
  "assets": [
    {
      "name": "notes.txt",
      "browser_download_url": "https://github.com/riririyo/mio-ime/releases/download/build-20261204-1530-abc1234/notes.txt"
    },
    {
      "url": "https://api.github.com/repos/riririyo/mio-ime/releases/assets/9",
      "name": "sakiyomi.msi",
      "uploader": {"login": "github-actions[bot]", "id": 41898282},
      "content_type": "application/x-msi",
      "size": 123456789,
      "digest": "sha256:ABCDEF0123456789abcdef0123456789abcdef0123456789abcdef0123456789",
      "browser_download_url": "https://github.com/riririyo/mio-ime/releases/download/build-20261204-1530-abc1234/sakiyomi.msi"
    }
  ]
})";

TEST(SakiyomiUpdateTest, ParseLatestRelease) {
  ReleaseInfo info;
  ASSERT_TRUE(ParseLatestRelease(kJson, &info));
  EXPECT_EQ(info.tag, "build-20261204-1530-abc1234");
  EXPECT_EQ(info.msi_url,
            "https://github.com/riririyo/mio-ime/releases/download/"
            "build-20261204-1530-abc1234/sakiyomi.msi");
  EXPECT_EQ(info.msi_sha256,
            "abcdef0123456789abcdef0123456789abcdef0123456789abcdef0123456789");
  EXPECT_EQ(info.msi_size, 123456789u);
  EXPECT_NE(info.page_url.find("/releases/tag/"), std::string::npos);
  EXPECT_TRUE(IsTrustedRelease(info));
}

// The page is the release's, wherever the author stands in the answer.
TEST(SakiyomiUpdateTest, ParseLatestReleaseAuthorFirst) {
  std::string json = kJson;
  json.insert(1, "\"author\": {\"html_url\": \"https://github.com/someone\"},");
  ReleaseInfo info;
  ASSERT_TRUE(ParseLatestRelease(json, &info));
  EXPECT_EQ(info.page_url,
            "https://github.com/riririyo/mio-ime/releases/tag/"
            "build-20261204-1530-abc1234");
  EXPECT_TRUE(IsTrustedRelease(info));
}

// Size and checksum belong to the msi, in whatever order GitHub writes the
// keys, and never to the uploader or to another file.
TEST(SakiyomiUpdateTest, ParseLatestReleaseAnyOrder) {
  const std::string head =
      R"({"html_url": "https://github.com/a/b/releases/tag/build-20261204-1530-abc", "tag_name": "build-20261204-1530-abc", "assets": [{"name": "x \"{[ ]}.txt", "size": 1, "digest": "sha256:11", "browser_download_url": "https://github.com/a/b/releases/download/build-20261204-1530-abc/x.txt"}, )";
  const std::string name = R"("name": "mio } ].msi")";
  const std::string size = R"("size": 116105216)";
  const std::string digest = "\"digest\": \"sha256:" + std::string(64, 'b') + "\"";
  const std::string uploader =
      R"("uploader": {"login": "u", "size": 7, "digest": "sha256:77", "x": {"size": 8}})";
  const std::string url =
      R"("browser_download_url": "https://github.com/a/b/releases/download/build-20261204-1530-abc/mio.msi")";
  std::string parts[] = {name, size, digest, uploader, url};
  std::sort(std::begin(parts), std::end(parts));
  do {
    std::string asset;
    for (const std::string& part : parts) {
      asset += (asset.empty() ? "" : ", ") + part;
    }
    ReleaseInfo info;
    ASSERT_TRUE(ParseLatestRelease(
        head + "{" + asset + R"(}, {"size": 9, "name": "z"}], "body": "[{"})",
        &info));
    EXPECT_EQ(info.msi_size, 116105216u) << asset;
    EXPECT_EQ(info.msi_sha256, std::string(64, 'b')) << asset;
    EXPECT_TRUE(IsTrustedRelease(info)) << asset;
  } while (std::next_permutation(std::begin(parts), std::end(parts)));
  // Cut off in the middle.
  ReleaseInfo info;
  EXPECT_FALSE(ParseLatestRelease(head + "{" + url, &info));
}

TEST(SakiyomiUpdateTest, ParseLatestReleaseWithoutSize) {
  ReleaseInfo info;
  ASSERT_TRUE(ParseLatestRelease(
      "{\"tag_name\": \"build-20261204-1530-abc\", \"assets\": [{\"name\": "
      "\"a.msi\", \"browser_download_url\": \"https://github.com/riririyo/"
      "mio-ime/releases/download/b/a.msi\"}]}",
      &info));
  EXPECT_EQ(info.msi_size, 0u);
  EXPECT_TRUE(info.msi_sha256.empty());
}

TEST(SakiyomiUpdateTest, ParseLatestReleaseFailures) {
  ReleaseInfo info;
  EXPECT_FALSE(ParseLatestRelease("", &info));
  EXPECT_FALSE(ParseLatestRelease("{\"message\": \"Not Found\"}", &info));
  // No msi asset.
  EXPECT_FALSE(ParseLatestRelease(
      "{\"tag_name\": \"build-20261204-1530-abc\", \"assets\": []}", &info));
  // Rate limit answer.
  EXPECT_FALSE(ParseLatestRelease(
      "{\"message\": \"API rate limit exceeded\", \"documentation_url\": "
      "\"https://docs.github.com\"}",
      &info));
}

ReleaseInfo Release(const std::string& repository, const std::string& file) {
  ReleaseInfo info;
  info.tag = "build-20261204-1530-abc1234";
  info.page_url =
      "https://github.com/" + repository + "/releases/tag/" + info.tag;
  info.msi_url = "https://github.com/" + repository + "/releases/download/" +
                 info.tag + "/" + file;
  info.msi_size = 123456789;
  info.msi_sha256 = std::string(64, 'a');
  return info;
}

TEST(SakiyomiUpdateTest, TrustedRelease) {
  const std::string ours = SAKIYOMI_GITHUB_REPOSITORY;
  EXPECT_TRUE(IsTrustedRelease(Release(ours, "mio.msi")));
  EXPECT_TRUE(IsTrustedRelease(Release(ours, "sakiyomi.msi")));
  EXPECT_FALSE(IsTrustedRelease(ReleaseInfo()));
  // Only an msi, with a plain name.
  for (const char* file :
       {"", ".msi", "a.exe", "a b.msi", "a.msi\" & calc", "a%2Fb.msi",
        "x/a.msi", "../a.msi", "a.exe?x=.msi", "a.exe#.msi", "a\\b.msi"}) {
    EXPECT_FALSE(IsTrustedRelease(Release(ours, file))) << file;
  }
  // Other places.
  const std::string rest =
      "/releases/download/build-20261204-1530-abc1234/mio.msi";
  for (const std::string& url : {
           "http://github.com/" + ours + rest,
           "https://evil.example/" + ours + rest,
           "https://github.com.evil.example/" + ours + rest,
           "https://github.com@evil.example/" + ours + rest,
           "https://github.com/" + ours + "/raw/main/mio.msi",
           // The file of another release.
           "https://github.com/" + ours +
               "/releases/download/build-20261204-1531-abc1234/mio.msi",
           // Another repository than the release's own page.
           "https://github.com/someone/else" + rest,
           "https://github.com/" + ours + "-x" + rest,
           // Redirect targets are followed by the HTTP layers, never named.
           std::string("https://release-assets.githubusercontent.com/x/a.msi"),
       }) {
    ReleaseInfo info = Release(ours, "mio.msi");
    info.msi_url = url;
    EXPECT_FALSE(IsTrustedRelease(info)) << url;
  }
  ReleaseInfo no_page = Release(ours, "mio.msi");
  no_page.page_url.clear();
  EXPECT_FALSE(IsTrustedRelease(no_page));
  // The name that this build knows: as before, a missing checksum is allowed.
  ReleaseInfo no_digest = Release(ours, "mio.msi");
  no_digest.msi_sha256.clear();
  no_digest.msi_size = 0;
  EXPECT_TRUE(IsTrustedRelease(no_digest));
}

// The GitHub user (or the repository) was renamed after this build: the
// question by number is still answered, with the new name in every URL.
TEST(SakiyomiUpdateTest, TrustedReleaseAfterRename) {
  for (const char* name : {"new-name/mio-ime", "riririyo/mio", "a/b.c_d"}) {
    EXPECT_TRUE(IsTrustedRelease(Release(name, "mio.msi"))) << name;
    // Then the file must be checked: no size or no checksum, no download.
    ReleaseInfo info = Release(name, "mio.msi");
    info.msi_sha256.clear();
    EXPECT_FALSE(IsTrustedRelease(info)) << name;
    info.msi_sha256 = "abc";
    EXPECT_FALSE(IsTrustedRelease(info)) << name;
    info = Release(name, "mio.msi");
    info.msi_size = 0;
    EXPECT_FALSE(IsTrustedRelease(info)) << name;
  }
  for (const char* name : {"", "a", "a/", "/b", "a/..", "../b", "a b/c",
                           "a/b/c", "a?/b", "a%2Fb/c"}) {
    EXPECT_FALSE(IsTrustedRelease(Release(name, "mio.msi"))) << name;
  }
}

// Round 9: every URL comes from the one repository name.
TEST(SakiyomiUpdateTest, UrlsComeFromOneRepositoryName) {
  const std::string repo = sakiyomi_urls::kRepositoryUrl;
  EXPECT_EQ(repo, "https://github.com/riririyo/mio-ime");
  EXPECT_EQ(std::string(sakiyomi_urls::kIssuesUrl), repo + "/issues");
  EXPECT_EQ(std::string(kLatestReleasePageUrl), repo + "/releases/latest");
  EXPECT_EQ(std::string(kDownloadUrlPrefix), repo + "/releases/download/");
  // Asked by the number of the repository, which a rename does not change.
  EXPECT_EQ(std::string(kLatestReleaseApiUrl),
            "https://api.github.com/repositories/1506671497/releases/latest");
}

TEST(SakiyomiUpdateTest, BuildIdForPeople) {
  // UTC 15:30 is 0:30 the next day in Japan.
  EXPECT_EQ(BuildIdForPeople("20261204-1530-abc1234", 540),
            "2026年12月5日 0:30");
  EXPECT_EQ(BuildIdForPeople("build-20261204-0105-abc1234", 0),
            "2026年12月4日 1:05");
  // Year and leap-day boundaries.
  EXPECT_EQ(BuildIdForPeople("20261231-2300-abc", 540), "2027年1月1日 8:00");
  EXPECT_EQ(BuildIdForPeople("20240228-2300-abc", 540), "2024年2月29日 8:00");
  EXPECT_EQ(BuildIdForPeople("20260101-0030-abc", -60),
            "2025年12月31日 23:30");
  // Not a build id.
  EXPECT_EQ(BuildIdForPeople("dev", 540), "開発版");
  EXPECT_EQ(BuildIdForPeople("20261304-1530-abc", 540), "開発版");
  EXPECT_EQ(BuildIdForPeople("20260230-1530-abc", 540), "開発版");
  EXPECT_EQ(BuildIdForPeople("20261204-2460-abc", 540), "開発版");
}

TEST(SakiyomiUpdateTest, VersionChangeText) {
  EXPECT_EQ(VersionChangeText("20261204-1530-abc", "build-20261215-0000-def",
                              540),
            "今の版：2026年12月5日 0:30 → 新しい版：2026年12月15日 9:00");
  EXPECT_EQ(VersionChangeText("dev", "build-20261215-0000-def", 540),
            "今の版：開発版 → 新しい版：2026年12月15日 9:00");
}

TEST(SakiyomiUpdateTest, DownloadProgress) {
  EXPECT_EQ(DownloadPercent(0, 0), -1);
  EXPECT_EQ(DownloadPercent(0, 200), 0);
  EXPECT_EQ(DownloadPercent(84, 200), 42);
  EXPECT_EQ(DownloadPercent(200, 200), 100);
  EXPECT_EQ(DownloadPercent(300, 200), 100);
  EXPECT_EQ(DownloadProgressText(84, 200), "ダウンロードしています… 42%");
  EXPECT_EQ(DownloadProgressText(12897485, 0),
            "ダウンロードしています… 12.3 MB");
}

TEST(SakiyomiUpdateTest, InstallExitCodes) {
  EXPECT_EQ(ClassifyInstallExitCode(0), InstallOutcome::kDone);
  EXPECT_EQ(ClassifyInstallExitCode(3010),
            InstallOutcome::kDoneCleanupAtRestart);
  EXPECT_EQ(ClassifyInstallExitCode(1641),
            InstallOutcome::kDoneCleanupAtRestart);
  EXPECT_EQ(ClassifyInstallExitCode(1223), InstallOutcome::kDeclined);
  EXPECT_EQ(ClassifyInstallExitCode(1602), InstallOutcome::kDeclined);
  EXPECT_EQ(ClassifyInstallExitCode(1618), InstallOutcome::kBusy);
  EXPECT_EQ(ClassifyInstallExitCode(1603), InstallOutcome::kFailed);
  EXPECT_EQ(ClassifyInstallExitCode(1638), InstallOutcome::kFailed);
  EXPECT_EQ(ClassifyInstallExitCode(5), InstallOutcome::kFailed);
}

TEST(SakiyomiUpdateTest, Messages) {
  // Done: no restart is asked for, nothing to retry.
  const Message done = InstallMessage(InstallOutcome::kDone);
  EXPECT_NE(done.title.find("再起動は不要"), std::string::npos);
  EXPECT_FALSE(done.retry);
  EXPECT_FALSE(done.browser);
  const Message later = InstallMessage(InstallOutcome::kDoneCleanupAtRestart);
  EXPECT_FALSE(later.retry);
  // Declined / busy: try again, the browser is no help.
  EXPECT_TRUE(InstallMessage(InstallOutcome::kDeclined).retry);
  EXPECT_FALSE(InstallMessage(InstallOutcome::kDeclined).browser);
  EXPECT_TRUE(InstallMessage(InstallOutcome::kBusy).retry);
  EXPECT_FALSE(InstallMessage(InstallOutcome::kBusy).browser);
  EXPECT_TRUE(InstallMessage(InstallOutcome::kFailed).retry);
  EXPECT_TRUE(InstallMessage(InstallOutcome::kFailed).browser);
  // Offline: no "open in the browser" (it cannot work either).
  EXPECT_FALSE(CheckFailedMessage(true).browser);
  EXPECT_TRUE(CheckFailedMessage(true).retry);
  EXPECT_TRUE(CheckFailedMessage(false).browser);
  EXPECT_FALSE(DownloadFailedMessage(true).browser);
  EXPECT_TRUE(DownloadFailedMessage(false).browser);
  EXPECT_FALSE(UntrustedDownloadMessage().retry);
  EXPECT_TRUE(ChecksumFailedMessage().retry);
  EXPECT_TRUE(DownloadCancelledMessage().retry);
  // No message is a yes/no question, and none shows English error codes.
  for (const Message& m :
       {done, later, InstallMessage(InstallOutcome::kDeclined),
        InstallMessage(InstallOutcome::kBusy),
        InstallMessage(InstallOutcome::kFailed), CheckFailedMessage(true),
        CheckFailedMessage(false), DownloadFailedMessage(true),
        DownloadFailedMessage(false), DownloadCancelledMessage(),
        ChecksumFailedMessage(), UntrustedDownloadMessage()}) {
    EXPECT_FALSE(m.title.empty());
    EXPECT_EQ(m.title.find("？"), std::string::npos) << m.title;
    EXPECT_EQ(m.body.find("？"), std::string::npos) << m.body;
    EXPECT_EQ(m.body.find("WinHttp"), std::string::npos) << m.body;
    EXPECT_EQ(m.body.find("Mozc"), std::string::npos) << m.body;
  }
}

}  // namespace
}  // namespace mozc::sakiyomi_update
