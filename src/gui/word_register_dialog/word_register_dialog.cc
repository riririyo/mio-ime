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

#include "gui/word_register_dialog/word_register_dialog.h"

#include <QClipboard>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>
#include <QtGui>
#include <cstdint>
#include <cstdlib>
#include <initializer_list>
#include <string>
#include <vector>

#include "absl/log/check.h"
#include "absl/log/log.h"
#include "absl/status/status.h"
#include "absl/time/time.h"
#include "base/const.h"
#include "client/client.h"
#include "data_manager/pos_list_provider.h"
#include "dictionary/user_dictionary_storage.h"
#include "dictionary/user_dictionary_util.h"
#include "dictionary/user_pos.h"
#include "gui/base/util.h"
#include "gui/config_dialog/mio_style.h"
#include "gui/config_dialog/mio_widgets.h"
#include "protocol/user_dictionary_storage.pb.h"

#if defined(__ANDROID__) || defined(__wasm__)
#error "This platform is not supported."
#endif  // __ANDROID__ || __wasm__

#ifdef _WIN32
// clang-format off
#include <windows.h>
#include <imm.h>
// clang-format on

#include <memory>

#include "base/win32/wide_char.h"
#endif  // _WIN32

namespace mozc {
namespace gui {

using mozc::UserDictionaryStorage;
using mozc::user_dictionary::UserDictionary;

namespace {
constexpr absl::Duration kSessionTimeout = absl::Milliseconds(100000);
constexpr int kMaxEditLength = 100;
constexpr int kMaxReverseConversionLength = 30;

QString GetEnv(const char* envname) {
#if defined(_WIN32)
  const std::wstring wenvname = mozc::win32::Utf8ToWide(envname);
  const DWORD buffer_size =
      ::GetEnvironmentVariable(wenvname.c_str(), nullptr, 0);
  if (buffer_size == 0) {
    return QLatin1String("");
  }
  auto buffer = std::make_unique<wchar_t[]>(buffer_size);
  const DWORD num_copied =
      ::GetEnvironmentVariable(wenvname.c_str(), buffer.get(), buffer_size);
  if (num_copied > 0) {
    // The size of wchar_t can be 2 or 4.
    if (sizeof(wchar_t) == sizeof(ushort)) {
      // On Windows the size of wchar_t is 2.
      return QString::fromUtf16(reinterpret_cast<const ushort*>(buffer.get()));
    } else {
      // This is a fallback just in case.
      return QString::fromUcs4(reinterpret_cast<const uint*>(buffer.get()));
    }
  }
  return QLatin1String("");
#endif  // _WIN32
#if defined(__APPLE__) || defined(__linux__)
  return QString::fromUtf8(::getenv(envname));
#endif  // __APPLE__ or __linux__
  // TODO(team): Support other platforms.
  return QLatin1String("");
}
}  // namespace

WordRegisterDialog::WordRegisterDialog()
    : is_available_(true),
      storage_(std::make_unique<UserDictionaryStorage>()),
      client_(client::ClientFactory::NewClient()) {
  Build();
  setWindowFlags(Qt::WindowSystemMenuHint | Qt::WindowCloseButtonHint |
                 Qt::WindowStaysOnTopHint);
  setWindowModality(Qt::NonModal);

  reading_->setMaxLength(kMaxEditLength);
  word_->setMaxLength(kMaxEditLength);

  if (!SetDefaultEntryFromEnvironmentVariable()) {
#ifdef _WIN32
    // On Windows, try to use clipboard as a fallback.
    SetDefaultEntryFromClipboard();
#endif  // _WIN32
  }

  client_->set_timeout(kSessionTimeout);

  if (!storage_->Load().ok()) {
    LOG(WARNING) << "UserDictionaryStorage::Load() failed";
  }

  if (!storage_->Lock()) {
    mio::Say(this, windowTitle(),
             QStringLiteral("辞書ツールを閉じてから、単語を登録してください。"));
    is_available_ = false;
    return;
  }

  // Initialize ComboBox
  const std::vector<std::string> pos_set = pos_list_provider_.GetPosList();
  CHECK(!pos_set.empty());

  for (const std::string& pos : pos_set) {
    CHECK(!pos.empty());
    pos_->addItem(QString::fromUtf8(pos.c_str()));
  }
  // Set the default POS to "名詞" indexed with 1.
  pos_->setCurrentIndex(
      pos_list_provider_.GetPosListDefaultIndex());
  DCHECK(pos_->currentText() == "名詞")
      << "The default POS is not 名詞";

  // Create new dictionary if empty
  if (!storage_->Exists().ok() || storage_->dictionaries_size() == 0) {
    const QString name = QStringLiteral("ユーザー辞書 1");
    if (!storage_->CreateDictionary(name.toStdString()).ok()) {
      LOG(ERROR) << "Failed to create a new dictionary.";
      is_available_ = false;
      return;
    }
  }

  // Load Dictionary List
  {
    CHECK_GT(storage_->dictionaries_size(), 0);
    for (const auto& dictionary : storage_->GetProto().dictionaries()) {
      dictionary_->addItem(QString::fromUtf8(dictionary.name().c_str()));
    }
  }

  connect(word_, SIGNAL(textChanged(const QString&)), this,
          SLOT(LineEditChanged(const QString&)));
  connect(reading_, SIGNAL(textChanged(const QString&)), this,
          SLOT(LineEditChanged(const QString&)));
  connect(word_, SIGNAL(editingFinished()), this,
          SLOT(CompleteReading()));

  if (!word_->text().isEmpty()) {
    reading_->setFocus(Qt::OtherFocusReason);
    if (!reading_->text().isEmpty()) {
      reading_->selectAll();
    }
  }

  UpdateUIStatus();

  // Turn on IME
  EnableIME();
}

void WordRegisterDialog::Build() {
  setWindowTitle(QStringLiteral("単語登録"));
  auto* column = new QVBoxLayout(this);
  column->setContentsMargins(20, 16, 20, 16);
  column->setSpacing(6);
  const auto add = [this, column](const QString& name, QWidget* field) {
    auto* label = new QLabel(name, this);
    label->setBuddy(field);
    column->addWidget(label);
    column->addWidget(field);
    column->addSpacing(8);
    return label;
  };
  word_ = new QLineEdit(this);
  word_->setMinimumWidth(340);
  add(QStringLiteral("単語"), word_);
  reading_ = new QLineEdit(this);
  add(QStringLiteral("よみ（ひらがな）"), reading_);
  pos_ = new mio::Select(this);
  dictionary_ = new mio::Select(this);
  pos_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
  dictionary_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
  QLabel* pos_label = add(QStringLiteral("品詞"), pos_);
  QLabel* dictionary_label = add(QStringLiteral("登録する辞書"), dictionary_);

  auto* buttons = new QHBoxLayout;
  buttons->setSpacing(8);
  column->addSpacing(4);
  column->addLayout(buttons);
  auto* open = new QPushButton(QStringLiteral("辞書を開く"), this);
  mio::SetKind(open, mio::Kind::kQuiet);
  auto* cancel = new QPushButton(QStringLiteral("キャンセル"), this);
  register_ = new QPushButton(QStringLiteral("登録"), this);
  mio::SetKind(register_, mio::Kind::kPrimary);
  register_->setMinimumWidth(96);
  register_->setDefault(true);
  buttons->addWidget(open);
  buttons->addStretch();
  buttons->addWidget(cancel);
  buttons->addWidget(register_);
  connect(open, &QPushButton::clicked, this,
          &WordRegisterDialog::LaunchDictionaryTool);
  connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
  connect(register_, &QPushButton::clicked, this,
          &WordRegisterDialog::Register);

  // The small form: the part of speech is the default (noun) and the word goes
  // to the first dictionary.
  if (qEnvironmentVariableIsSet("RUN_WITH_YOU_QUICK_WORD")) {
    for (QWidget* w : std::initializer_list<QWidget*>{
             pos_label, pos_, dictionary_label, dictionary_}) {
      w->hide();
    }
    // The room after a field that is not there.
    for (int i = column->count() - 1; i > 0; --i) {
      QLayoutItem* item = column->itemAt(i);
      if (item->spacerItem() == nullptr) continue;
      QWidget* before = column->itemAt(i - 1)->widget();
      if (before != nullptr && before->isHidden()) {
        delete column->takeAt(i);
      }
    }
  }
  mio::DressWindow(this);
  column->setSizeConstraint(QLayout::SetFixedSize);
}

WordRegisterDialog::~WordRegisterDialog() = default;

bool WordRegisterDialog::IsAvailable() const { return is_available_; }

void WordRegisterDialog::LineEditChanged(const QString& str) {
  UpdateUIStatus();
}

void WordRegisterDialog::CompleteReading() {
  if (reading_->text().isEmpty()) {
    reading_->setText(GetReading(word_->text()));
    reading_->selectAll();
  }
  UpdateUIStatus();
}

void WordRegisterDialog::UpdateUIStatus() {
  register_->setEnabled(!reading_->text().isEmpty() &&
                        !word_->text().isEmpty());
}

void WordRegisterDialog::Register() {
  QString problem;
  switch (SaveEntry()) {
    case EMPTY_KEY:
    case EMPTY_VALUE:
      return;
    case INVALID_KEY:
      mio::Say(this, windowTitle(),
               QStringLiteral("よみに使えない文字があります。ひらがなで入力して"
                              "ください。"));
      reading_->setFocus();
      return;
    case FATAL_ERROR:
    case SAVE_FAILURE:
      problem = QStringLiteral("辞書に登録できませんでした。");
      break;
    case SAVE_SUCCESS:
      break;
  }
  if (!problem.isEmpty()) mio::Say(this, windowTitle(), problem);
  accept();
}

WordRegisterDialog::ErrorCode WordRegisterDialog::SaveEntry() {
  const std::string key = reading_->text().toStdString();
  const std::string value = word_->text().toStdString();
  UserDictionary::PosType pos = dictionary::UserPos::ToPosType(
      pos_->currentText().toStdString());

  if (key.empty()) {
    return EMPTY_KEY;
  }

  if (value.empty()) {
    return EMPTY_VALUE;
  }

  if (!user_dictionary::IsValidReading(key)) {
    return INVALID_KEY;
  }

  if (!UserDictionary::PosType_IsValid(pos)) {
    LOG(ERROR) << "POS is invalid";
    return FATAL_ERROR;
  }

  const int index = dictionary_->currentIndex();
  if (index < 0 || index >= storage_->dictionaries_size()) {
    LOG(ERROR) << "index is out of range";
    return FATAL_ERROR;
  }

  UserDictionary* dic = storage_->GetProto().mutable_dictionaries(index);
  CHECK(dic);

  if (dic->name() != dictionary_->currentText().toStdString().c_str()) {
    LOG(ERROR) << "Inconsistent dictionary name";
    return FATAL_ERROR;
  }

  UserDictionary::Entry* entry = dic->add_entries();
  CHECK(entry);
  entry->set_key(key);
  entry->set_value(value);
  entry->set_pos(pos);

  if (absl::Status s = storage_->Save(); !s.ok()) {
    LOG(ERROR) << "Cannot save dictionary: " << s;
    return SAVE_FAILURE;
  }

  if (!client_->PingServer()) {
    LOG(WARNING) << "Server is not running. Do nothing";
    return SAVE_SUCCESS;
  }

#ifndef __APPLE__
  // Update server version if need be.
  if (!client_->CheckVersionOrRestartServer()) {
    LOG(ERROR) << "CheckVersionOrRestartServer failed";
    return SAVE_SUCCESS;
  }
#endif  // __APPLE__

  if (!client_->Reload()) {
    LOG(ERROR) << "Reload command failed";
    return SAVE_SUCCESS;
  }

  return SAVE_SUCCESS;
}

void WordRegisterDialog::LaunchDictionaryTool() {
  storage_->UnLock();
  client_->LaunchTool("dictionary_tool", "");
  QWidget::close();
}

QString WordRegisterDialog::GetReading(const QString& str) {
  if (str.isEmpty()) {
    LOG(ERROR) << "given string is empty";
    return QLatin1String("");
  }

  if (str.size() >= kMaxReverseConversionLength) {
    LOG(ERROR) << "too long input";
    return QLatin1String("");
  }

  commands::Output output;
  {
    commands::KeyEvent key;
    key.set_special_key(commands::KeyEvent::ON);
    if (!client_->SendKey(key, &output)) {
      LOG(ERROR) << "SendKey failed";
      return QLatin1String("");
    }

    commands::SessionCommand command;
    command.set_type(commands::SessionCommand::CONVERT_REVERSE);
    command.set_text(str.toStdString());

    if (!client_->SendCommand(command, &output)) {
      LOG(ERROR) << "SendCommand failed";
      return QLatin1String("");
    }

    commands::Output dummy_output;
    command.set_type(commands::SessionCommand::REVERT);
    client_->SendCommand(command, &dummy_output);
  }

  if (!output.has_preedit()) {
    LOG(ERROR) << "No preedit";
    return QLatin1String("");
  }

  std::string key;
  for (const commands::Preedit::Segment& segment : output.preedit().segment()) {
    if (!segment.has_key()) {
      LOG(ERROR) << "No segment";
      return QLatin1String("");
    }
    key.append(segment.key());
  }

  if (key.empty() || !user_dictionary::IsValidReading(key)) {
    LOG(WARNING) << "containing invalid characters";
    return QLatin1String("");
  }

  return QString::fromUtf8(key.c_str());
}

// Get default value from Clipboard
void WordRegisterDialog::SetDefaultEntryFromClipboard() {
  if (QApplication::clipboard() == nullptr) {
    return;
  }
  CopyCurrentSelectionToClipboard();
  const QString value = TrimValue(QApplication::clipboard()->text());
  word_->setText(value);
  reading_->setText(GetReading(value));
}

void WordRegisterDialog::CopyCurrentSelectionToClipboard() {
#ifdef _WIN32
  const HWND foreground_window = ::GetForegroundWindow();
  if (foreground_window == nullptr) {
    LOG(ERROR) << "GetForegroundWindow() failed: " << ::GetLastError();
    return;
  }

  const DWORD thread_id =
      ::GetWindowThreadProcessId(foreground_window, nullptr);

  if (!::AttachThreadInput(::GetCurrentThreadId(), thread_id, TRUE)) {
    LOG(ERROR) << "AttachThreadInput failed: " << ::GetLastError();
    return;
  }

  const HWND focus_window = ::GetFocus();

  ::AttachThreadInput(::GetCurrentThreadId(), thread_id, FALSE);

  if (focus_window == nullptr || !::IsWindow(focus_window)) {
    LOG(WARNING) << "No focus window";
    return;
  }

  constexpr DWORD kSendMessageTimeout = 10 * 1000;  // 10sec.
  const LRESULT send_result = ::SendMessageTimeout(
      focus_window, WM_COPY, 0, 0, SMTO_NORMAL, kSendMessageTimeout, nullptr);
  if (send_result == 0) {
    LOG(ERROR) << "SendMessageTimeout() failed: " << ::GetLastError();
  }
#endif  // _WIN32
}

bool WordRegisterDialog::SetDefaultEntryFromEnvironmentVariable() {
  const QString entry = TrimValue(GetEnv(mozc::kWordRegisterEnvironmentName));
  if (entry.isEmpty()) {
    return false;
  }
  word_->setText(entry);

  QString reading_string =
      TrimValue(GetEnv(mozc::kWordRegisterEnvironmentReadingName));
  if (reading_string.isEmpty()) {
    reading_string = GetReading(entry);
  }
  reading_->setText(reading_string);

  return true;
}

QString WordRegisterDialog::TrimValue(const QString& str) const {
  return str.trimmed()
      .replace(QLatin1Char('\r'), QLatin1String(""))
      .replace(QLatin1Char('\n'), QLatin1String(""));
}

void WordRegisterDialog::EnableIME() {
#ifdef _WIN32
  // TODO(taku): implement it for other platform.
  HIMC himc = ::ImmGetContext(reinterpret_cast<HWND>(winId()));
  if (himc != nullptr) {
    ::ImmSetOpenStatus(himc, TRUE);
  }
#endif  // _WIN32
}
}  // namespace gui
}  // namespace mozc
