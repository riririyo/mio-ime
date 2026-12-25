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

#include "gui/error_message_dialog/error_message_dialog.h"

#include <QAbstractButton>
#include <QMessageBox>
#include <QTimer>
#include <string>

#include "absl/flags/flag.h"
#include "gui/config_dialog/mio_widgets.h"

ABSL_FLAG(std::string, error_type, "", "type of error");

namespace mozc {
namespace gui {
namespace {

// What happened, and what to do now.
void OnFatal(const QString &what, const QString &todo) {
  QMessageBox message_box(
      QMessageBox::NoIcon, QStringLiteral("mio"),
      QStringLiteral("<b>%1</b>").arg(what), QMessageBox::Ok, nullptr,
      Qt::Dialog | Qt::MSWindowsFixedSizeDialogHint | Qt::WindowStaysOnTopHint);
  message_box.setInformativeText(todo);
  message_box.button(QMessageBox::Ok)->setText(QStringLiteral("閉じる"));
  mio::DressMessage(&message_box);
  DeleyedMessageDialogHandler handler(&message_box);
  handler.Exec();
}
}  // namespace

DeleyedMessageDialogHandler::DeleyedMessageDialogHandler(
    QMessageBox *message_box)
    : message_box_(message_box) {}

DeleyedMessageDialogHandler::~DeleyedMessageDialogHandler() = default;

void DeleyedMessageDialogHandler::Exec() {
  constexpr int kDisableInterval = 3000;
  QTimer::singleShot(kDisableInterval, this, SLOT(EnableOkButton()));
  QAbstractButton *button = message_box_->button(QMessageBox::Ok);
  if (button != nullptr) {
    button->setEnabled(false);
  }
  message_box_->exec();
}

void DeleyedMessageDialogHandler::EnableOkButton() {
  QAbstractButton *button = message_box_->button(QMessageBox::Ok);
  if (button != nullptr) {
    button->setEnabled(true);
  }
}

void ErrorMessageDialog::Show() {
  const std::string type = absl::GetFlag(FLAGS_error_type);
  const QString reopen =
      QStringLiteral("使っているアプリを一度閉じて、開き直してください。"
                     "それでも直らないときは PC を再起動してください。");
  const QString restart = QStringLiteral("PC を再起動してください。");
  if (type == "server_timeout") {
    OnFatal(QStringLiteral("変換が応答していません"), reopen);
  } else if (type == "server_broken_message") {
    OnFatal(QStringLiteral("mio の部品のバージョンが合っていません"),
            QStringLiteral("PC を再起動してください。それでも直らないときは、"
                           "mio を入れ直してください。"));
  } else if (type == "server_version_mismatch" ||
             type == "renderer_version_mismatch") {
    OnFatal(QStringLiteral("mio が新しくなりました"), reopen);
  } else if (type == "server_shutdown") {
    OnFatal(QStringLiteral("変換が止まったため、動かし直しています"),
            QStringLiteral("少し待ってから入力してください。"));
  } else if (type == "server_fatal") {
    OnFatal(QStringLiteral("変換を始められませんでした"), restart);
  } else if (type == "renderer_fatal") {
    OnFatal(QStringLiteral("候補の一覧を表示できませんでした"), restart);
  }
}
}  // namespace gui
}  // namespace mozc
