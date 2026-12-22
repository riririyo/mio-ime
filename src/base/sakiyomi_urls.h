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

// sakiyomi: the one place that names the GitHub repository. Every URL that
// sakiyomi opens or asks (update check, release page, model download, help
// and About links) is made from SAKIYOMI_GITHUB_REPOSITORY below, so a rename
// of the GitHub user or repository is a change of this one line.
//
// A macro is used (and not a constexpr string) so that the derived URLs are
// plain string literals, usable as `inline constexpr char[]` and in other
// literals ("..." SAKIYOMI_GITHUB_REPOSITORY "...").

#ifndef MOZC_BASE_SAKIYOMI_URLS_H_
#define MOZC_BASE_SAKIYOMI_URLS_H_

// "<owner>/<repository>" on github.com.
#define SAKIYOMI_GITHUB_REPOSITORY "riririyo/mio-ime"
// The number that GitHub gave this repository ("id" in the answer of
// https://api.github.com/repos/<owner>/<repository>). It stays the same when
// the user or the repository is renamed or the repository is transferred, and
// no other repository ever gets it. The update check asks by this number, so
// that it goes on after a rename, and so that somebody who takes the old user
// name later cannot answer in our place. A repository that is deleted and
// made again has another number: installed versions would not find it.
#define SAKIYOMI_GITHUB_REPOSITORY_ID "1506671497"

namespace mozc::sakiyomi_urls {

// https://github.com/<owner>/<repository>
inline constexpr char kRepositoryUrl[] =
    "https://github.com/" SAKIYOMI_GITHUB_REPOSITORY;
// The issue list (help / "問題を知らせる").
inline constexpr char kIssuesUrl[] =
    "https://github.com/" SAKIYOMI_GITHUB_REPOSITORY "/issues";
// The page of the newest release (download by hand, no login needed).
inline constexpr char kLatestReleasePageUrl[] =
    "https://github.com/" SAKIYOMI_GITHUB_REPOSITORY "/releases/latest";
// Every release file is under this prefix ("<tag>/<file name>" follows).
inline constexpr char kReleaseDownloadPrefix[] =
    "https://github.com/" SAKIYOMI_GITHUB_REPOSITORY "/releases/download/";
// The unauthenticated GitHub REST question "which release is the newest",
// asked by the repository number (see SAKIYOMI_GITHUB_REPOSITORY_ID).
inline constexpr char kLatestReleaseApiUrl[] =
    "https://api.github.com/repositories/" SAKIYOMI_GITHUB_REPOSITORY_ID
    "/releases/latest";

}  // namespace mozc::sakiyomi_urls

#endif  // MOZC_BASE_SAKIYOMI_URLS_H_
