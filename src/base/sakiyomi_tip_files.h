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

// sakiyomi: updating without a restart. Pure file-name logic for the
// versioned copies of the TSF text-service DLLs (no Windows API, UTF-8
// names), used by win32/custom_action/custom_action.cc.
//
// The MSI stages mozc_tip64.dll / mozc_tip32.dll in "<install dir>\tip".
// At install time each staged DLL is copied to a new, unique name in the
// install directory, e.g. "mozc_tip64_000001db4c2a9f10.dll", and the COM
// server is registered with that copy. Applications that already loaded an
// older copy keep it; older copies are removed after the install (or at the
// next reboot if still in use).

#ifndef MOZC_BASE_SAKIYOMI_TIP_FILES_H_
#define MOZC_BASE_SAKIYOMI_TIP_FILES_H_

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace mozc::sakiyomi_tip {

// "mozc_tip64.dll" + 0x1a -> "mozc_tip64_000000000000001a.dll".
// Inserts "_" + 16 lower-case hex digits before the ".dll" extension (ASCII
// case-insensitive match, the original extension is kept). If `base_name`
// does not end in ".dll", "_<hex>" is appended.
std::string MakeVersionedTipName(std::string_view base_name, uint64_t stamp);

// True only for "mozc_tip32_" or "mozc_tip64_" followed by exactly 16 hex
// digits and ".dll", ASCII case-insensitive. False for the unversioned names
// ("mozc_tip64.dll", "mozc_tip64x.dll", "mozc_tip64arm.dll", ...).
bool IsVersionedTipName(std::string_view file_name);

// Returns the entries of `file_names` that are versioned TIP names and are
// not in `keep_names` (ASCII case-insensitive), in input order.
std::vector<std::string> TipFilesToRemove(
    const std::vector<std::string>& file_names,
    const std::vector<std::string>& keep_names);

// sakiyomi round 9 (names and install folder): the install folder moved from
// "Program Files (x86)\Mozc" to "Program Files (x86)\sakiyomi". The
// functions below decide which old folder to look at after an install and
// which files in it are sakiyomi's own leftovers. Nothing else is ever
// deleted there (see "Round 9: names and install folder" in SAKIYOMI.md).

// True for the TIP DLL names that sakiyomi (or the old package) put directly
// into an install folder: the versioned copies (IsVersionedTipName) and the
// unversioned "mozc_tip32.dll" / "mozc_tip64.dll" of builds before the
// versioned copies. ASCII case-insensitive. False for anything else.
bool IsLeftoverTipFileName(std::string_view file_name);

// True for "mozc_tip32.dll" and for versioned "mozc_tip32_<16 hex>.dll"
// (ASCII case-insensitive). Used to recognise the 32-bit TIP DLL, whose
// resources hold the input method icons.
bool IsTip32FileName(std::string_view file_name);

// Removes trailing '\' and '/' (a folder as Windows Installer writes it,
// "C:\Program Files (x86)\sakiyomi\", becomes "...\sakiyomi").
std::string TrimTrailingSeparators(std::string_view path);

// "C:\a\b" -> "C:\a"; "" when there is no separator. Trailing separators
// are removed first.
std::string ParentDirectory(std::string_view path);

// Splits custom action data "a|b|c" at '|'. Each part is trimmed of trailing
// separators; empty parts are dropped.
std::vector<std::string> SplitCustomActionData(std::string_view data);

// The old install folders to clean after an install into `install_dir`:
// `previous_dir` (the folder of the TIP that was registered before the
// install, may be empty) and "<parent of install_dir>\<legacy_dir_name>".
// Folders equal to `install_dir`, empty ones, ones without a parent (drive
// roots) and duplicates are left out (ASCII case-insensitive comparison,
// trailing separators ignored). Order: previous_dir first.
std::vector<std::string> LegacyInstallDirs(std::string_view install_dir,
                                           std::string_view previous_dir,
                                           std::string_view legacy_dir_name);

}  // namespace mozc::sakiyomi_tip

#endif  // MOZC_BASE_SAKIYOMI_TIP_FILES_H_
