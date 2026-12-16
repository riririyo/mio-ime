// Copyright 2010-2021, Google Inc.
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

// The main function of configure dialog for Mozc.

#include <QApplication>
#include <QDialog>
#include <QStringList>
#include <QtGui>
#include <string>

#include "base/system_util.h"
#include "gui/base/singleton_window_helper.h"
#include "gui/base/util.h"
#include "gui/config_dialog/config_dialog.h"
#include "gui/config_dialog/monthly_recap_dialog.h"
#include "gui/config_dialog/typing_history_dialog.h"
#include "gui/config_dialog/welcome_dialog.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif  // NOMINMAX
#include <windows.h>
#endif  // _WIN32

namespace {

#ifdef _WIN32
// sakiyomi: a dialog that is already open is told to show the "自分の情報"
// table (language bar item "自分の情報" while the settings are open). The
// open dialog has a hidden message-only window of this class; the new
// process posts the registered message to it. Same user, same desktop.
constexpr wchar_t kConfigDialogHostClass[] = L"SakiyomiConfigDialogHost";
constexpr wchar_t kShowMyInfoMessageName[] = L"SakiyomiConfigDialog.ShowMyInfo";

mozc::gui::ConfigDialog* g_config_dialog = nullptr;

UINT ShowMyInfoMessage() {
  static const UINT message = ::RegisterWindowMessageW(kShowMyInfoMessageName);
  return message;
}

LRESULT CALLBACK ConfigDialogHostProc(HWND hwnd, UINT message, WPARAM wparam,
                                      LPARAM lparam) {
  // Runs on the Qt thread (the window belongs to it), from its event loop.
  if (message != 0 && message == ShowMyInfoMessage()) {
    if (g_config_dialog != nullptr) g_config_dialog->ShowMyInfoField();
    return 0;
  }
  return ::DefWindowProcW(hwnd, message, wparam, lparam);
}

HWND CreateConfigDialogHost() {
  WNDCLASSEXW wc = {};
  wc.cbSize = sizeof(wc);
  wc.lpfnWndProc = ConfigDialogHostProc;
  wc.hInstance = ::GetModuleHandleW(nullptr);
  wc.lpszClassName = kConfigDialogHostClass;
  ::RegisterClassExW(&wc);  // fails harmlessly when already registered
  return ::CreateWindowExW(0, kConfigDialogHostClass, L"", 0, 0, 0, 0, 0,
                           HWND_MESSAGE, nullptr, wc.hInstance, nullptr);
}

void AskOpenDialogToShowMyInfo() {
  if (HWND host = ::FindWindowExW(HWND_MESSAGE, nullptr,
                                  kConfigDialogHostClass, nullptr)) {
    ::PostMessageW(host, ShowMyInfoMessage(), 0, 0);
  }
}

bool WantsMyInfo() {
  return qEnvironmentVariable("RUN_WITH_YOU_CONFIG_TAB") ==
         QStringLiteral("my_info");
}
#endif  // _WIN32

}  // namespace

int RunConfigDialog(int argc, char *argv[]) {
  Q_INIT_RESOURCE(qrc_config_dialog);
  auto app = mozc::gui::GuiUtil::InitQt(argc, argv);

  std::string name = "config_dialog.";
  name += mozc::SystemUtil::GetDesktopNameAsString();
  mozc::gui::SingletonWindowHelper window_helper(name);
  if (window_helper.FindPreviousWindow()) {
    // already running
#ifdef _WIN32
    if (WantsMyInfo()) AskOpenDialogToShowMyInfo();
#endif  // _WIN32
    window_helper.ActivatePreviousWindow();
    return -1;
  }

  mozc::gui::GuiUtil::InstallTranslator("config_dialog");
  mozc::gui::GuiUtil::InstallTranslator("keymap");
  mozc::gui::ConfigDialog mozc_config;
#ifdef _WIN32
  g_config_dialog = &mozc_config;
  HWND host = CreateConfigDialogHost();
#endif  // _WIN32

  mozc_config.show();
  mozc_config.raise();
  const int result = app->exec();
#ifdef _WIN32
  g_config_dialog = nullptr;
  if (host != nullptr) ::DestroyWindow(host);
#endif  // _WIN32
  return result;
}

// sakiyomi: モジレコ (what was typed and deleted) in the language bar menu.
int RunTypingHistoryDialog(int argc, char *argv[]) {
  auto app = mozc::gui::GuiUtil::InitQt(argc, argv);

  std::string name = "typing_history_dialog.";
  name += mozc::SystemUtil::GetDesktopNameAsString();
  mozc::gui::SingletonWindowHelper window_helper(name);
  if (window_helper.FindPreviousWindow()) {
    window_helper.ActivatePreviousWindow();
    return -1;
  }
  mozc::gui::TypingHistoryDialog::Run(nullptr);
  return 0;
}

// sakiyomi 月末まとめ: the recap window.
int RunMonthlyRecapDialog(int argc, char *argv[]) {
  auto app = mozc::gui::GuiUtil::InitQt(argc, argv);

  std::string name = "monthly_recap_dialog.";
  name += mozc::SystemUtil::GetDesktopNameAsString();
  mozc::gui::SingletonWindowHelper window_helper(name);
  if (window_helper.FindPreviousWindow()) {
    window_helper.ActivatePreviousWindow();
    return -1;
  }
  mozc::gui::MonthlyRecapDialog::Run(nullptr, /*prefer_previous=*/true);
  return 0;
}

// sakiyomi 月末まとめ: the small "先月のまとめができました" window.
int RunMonthlyRecapToastWindow(int argc, char *argv[]) {
  auto app = mozc::gui::GuiUtil::InitQt(argc, argv);
  return mozc::gui::RunMonthlyRecapToast(nullptr);
}

// sakiyomi "はじめに": the short tour (language bar menu, and once after
// installing).
int RunWelcomeDialog(int argc, char *argv[]) {
  auto app = mozc::gui::GuiUtil::InitQt(argc, argv);

  std::string name = "welcome_dialog.";
  name += mozc::SystemUtil::GetDesktopNameAsString();
  mozc::gui::SingletonWindowHelper window_helper(name);
  if (window_helper.FindPreviousWindow()) {
    window_helper.ActivatePreviousWindow();
    return -1;
  }
  if (qEnvironmentVariableIsSet("SAKIYOMI_WELCOME_FIRST_RUN")) {
    return mozc::gui::WelcomeDialog::RunFirstTime();
  }
  mozc::gui::WelcomeDialog::Run(nullptr);
  return 0;
}
