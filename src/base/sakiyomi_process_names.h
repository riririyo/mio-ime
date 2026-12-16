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

// sakiyomi: names of windows and kernel objects that more than one sakiyomi
// program uses. Kept in one header so that the program that owns an object
// and the programs that look for it cannot drift apart. Windows only in use,
// but plain constants (no Windows header), so the file compiles anywhere.
//
// All objects live in the "Local\" namespace: one per logon session, so two
// users on one PC never see each other's objects.

#ifndef MOZC_BASE_SAKIYOMI_PROCESS_NAMES_H_
#define MOZC_BASE_SAKIYOMI_PROCESS_NAMES_H_

namespace mozc::sakiyomi_process_names {

// ---- copy shelf (コピー棚) ----
// Window classes of the shelf (renderer/win32/copy_shelf.cc today; the copy
// shelf is moving to its own process, "mozc_broker.exe --mode=copy_shelf").
inline constexpr wchar_t kCopyShelfHostWindowClass[] = L"SakiyomiCopyShelfHost";
inline constexpr wchar_t kCopyShelfWindowClass[] = L"SakiyomiCopyShelf";
// Held while a shelf runs (one shelf per session).
inline constexpr wchar_t kCopyShelfMutexName[] = L"Local\\SakiyomiCopyShelf";
// Manual-reset event. The shelf process creates it when it starts and exits
// politely (saving what it keeps) when it is signalled. The updater signals
// it before an install so that no sakiyomi file is in use; afterwards the
// prelauncher starts the shelf again. A shelf that sees the event already
// signalled when it starts should reset it and run normally.
inline constexpr wchar_t kCopyShelfQuitEventName[] =
    L"Local\\SakiyomiCopyShelfQuit";

// ---- update (更新を確認) ----
// Held by the process that shows the update window, from start to end. A
// second "更新を確認" finds it and brings the existing window to the front
// instead of starting another check.
inline constexpr wchar_t kUpdateRunningMutexName[] =
    L"Local\\SakiyomiUpdateRunning";
// Held from the moment the user chose to update (download, install) until
// the install has ended. The settings dialog shows "更新しています…" while
// it exists and "更新を確認しています…" while only the one above exists.
inline constexpr wchar_t kUpdateInstallingMutexName[] =
    L"Local\\SakiyomiUpdateInstalling";
// Title of the update window (also used to find it).
inline constexpr wchar_t kUpdateWindowTitle[] = L"sakiyomi の更新";

}  // namespace mozc::sakiyomi_process_names

#endif  // MOZC_BASE_SAKIYOMI_PROCESS_NAMES_H_
